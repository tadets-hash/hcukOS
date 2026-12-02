// HashChaser beta1 - locked primary + overflow multi-pool manager
// SPDX-License-Identifier: GPL-3.0-or-later
#include "stratum_manager_hc.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "global_state.h"
#include "create_jobs_task.h"
#include "macros.h"
#include "nvs_config.h"
#include "utils.h"

static const char *TAG = "hc-stratum";

// a connection that has not delivered valid work for this long fails over to its next backup
static const int64_t FAILOVER_US = 90LL * 1000000LL;
// when running on a backup, retry the pool's preferred slot after this long
static const int64_t RETRY_PRIMARY_US = 30LL * 60LL * 1000000LL;

StratumManagerHC::StratumManagerHC() : StratumManagerDualPool()
{
    hc::HcState st;
    hc::loadState(st);
    PThreadGuard lock(m_mutex);
    buildCandidates(st.base);
    // replace the stock configs created by the base class before tasks are created
    reloadConfig(0);
    reloadConfig(1);
    ESP_LOGI(TAG, "HashChaser multi-pool manager (mode %d)", (int) m_profile.mode);
}

float StratumManagerHC::expectedStockGh()
{
    Board *board = SYSTEM_MODULE.getBoard();
    if (!board || !board->getAsics()) return 0;
    // GH/s = MHz * small cores * asics / 1000
    return (float) board->getDefaultAsicFrequency() * (float) board->getAsics()->getSmallCoreCount() *
           (float) board->getAsicCount() / 1000.0f;
}

void StratumManagerHC::buildCandidates(const hc::PoolProfile &p)
{
    m_profile = p;
    for (int ch = 0; ch < 2; ch++) {
        m_numCand[ch] = 0;
        m_candIdx[ch] = 0;
        m_switchUs[ch] = esp_timer_get_time();
        m_lastOkUs[ch] = 0;
    }
    auto add = [&](int ch, int8_t slot) {
        if (slot < 0 || slot >= hc::NUM_SLOTS) return;
        for (int i = 0; i < m_numCand[ch]; i++) if (m_cand[ch][i] == slot) return;
        hc::SlotCfg s;
        hc::loadSlot(slot, s);
        bool usable = s.enabled && s.host && s.host[0];
        hc::freeSlot(s);
        if (!usable) return;
        if (m_numCand[ch] < 1 + hc::MAX_BACKUPS) m_cand[ch][m_numCand[ch]++] = slot;
    };
    add(0, p.primary);
    for (int i = 0; i < hc::MAX_BACKUPS; i++) add(0, p.pBackups[i]);
    if (p.mode == hc::MODE_LOCKED) {
        add(1, p.overflow);
        for (int i = 0; i < hc::MAX_BACKUPS; i++) add(1, p.oBackups[i]);
    }
    m_lockGh = p.lockGh; // 0 = auto, resolved at dispatch time (ASICs may not be initialised yet)
    m_dither.acc = 0;
}

int StratumManagerHC::activeSlotLocked(int ch) const
{
    if (ch < 0 || ch > 1 || m_numCand[ch] == 0) return -1;
    return m_cand[ch][m_candIdx[ch] % m_numCand[ch]];
}

bool StratumManagerHC::reloadConfig(int ch)
{
    int slot = activeSlotLocked(ch);
    if (slot < 0) {
        // inactive connection: empty host keeps the stratum task idle
        return m_stratumConfig[ch]->assign("", 0, "", "", false, false, STRATUM_V1);
    }
    hc::SlotCfg s;
    hc::loadSlot(slot, s);
    if (s.protocol != 0) {
        ESP_LOGW(TAG, "slot %d uses SV2, HashChaser beta1 connects with SV1", slot + 1);
    }
    bool changed = m_stratumConfig[ch]->assign(s.host, s.port, s.user, s.pass, s.enonceSub, s.tls, STRATUM_V1);
    hc::freeSlot(s);
    return changed;
}

void StratumManagerHC::applyProfile(const hc::PoolProfile &p)
{
    PThreadGuard lock(m_mutex);
    buildCandidates(p);
    ESP_LOGI(TAG, "apply profile: mode=%s lock=%.1fGH/s pool1=slot%d pool2=slot%d", p.mode ? "locked+overflow" : "single",
             m_lockGh, activeSlotLocked(0) + 1, activeSlotLocked(1) + 1);
    StratumManager::loadSettings(false);
    if (m_stratumTasks[1] && m_numCand[1] == 0) {
        m_stratumTasks[1]->m_validNotify = false;
    }
}

void StratumManagerHC::loadSettings()
{
    // settings saved on the stock page (slots 1/2) or the pools page
    hc::PoolProfile p;
    {
        PThreadGuard lock(m_mutex);
        p = m_profile;
    }
    applyProfile(p);
}

void StratumManagerHC::switchCandidateLocked(int ch, int idx, const char *why)
{
    if (m_numCand[ch] == 0) return;
    int from = activeSlotLocked(ch);
    m_candIdx[ch] = idx % m_numCand[ch];
    m_switchUs[ch] = esp_timer_get_time();
    int to = activeSlotLocked(ch);
    ESP_LOGW(TAG, "pool %d: %s, slot %d -> slot %d", ch + 1, why, from + 1, to + 1);
    if (reloadConfig(ch)) {
        if (m_stratumTasks[ch]) {
            m_stratumTasks[ch]->m_validNotify = false;
            m_stratumTasks[ch]->triggerReconnect();
        }
        resetPoolSessionStats(ch);
        m_verificationCheckCount[ch] = 0;
        m_verificationFailCount[ch] = 0;
        clearVerifyBlocked(ch);
        if (m_pingTasks[ch]) m_pingTasks[ch]->reset();
    }
}

void StratumManagerHC::supervise()
{
    PThreadGuard lock(m_mutex);
    int64_t now = esp_timer_get_time();
    for (int ch = 0; ch < 2; ch++) {
        if (!m_stratumTasks[ch] || m_numCand[ch] == 0) continue;
        bool ok = m_stratumTasks[ch]->m_isConnected && m_stratumTasks[ch]->m_validNotify && !isVerifyBlocked(ch);
        if (ok) {
            m_lastOkUs[ch] = now;
            if (m_candIdx[ch] != 0 && (now - m_switchUs[ch]) > RETRY_PRIMARY_US) {
                switchCandidateLocked(ch, 0, "retrying preferred slot");
            }
            continue;
        }
        int64_t since = std::max(m_lastOkUs[ch], m_switchUs[ch]);
        if (m_numCand[ch] > 1 && (now - since) > FAILOVER_US) {
            switchCandidateLocked(ch, m_candIdx[ch] + 1, "no valid work, failing over");
        }
    }
}

void StratumManagerHC::reconnectTimerCallback(int index)
{
    PThreadGuard lock(m_mutex);
    if (isVerifyBlocked(index)) return;
    m_stratumTasks[index]->connect();
}

int StratumManagerHC::getNextActivePool()
{
    PThreadGuard lock(m_mutex);
    bool valid0 = m_stratumTasks[0] && m_stratumTasks[0]->m_validNotify && !isVerifyBlocked(0);
    bool valid1 = m_numCand[1] > 0 && m_stratumTasks[1] && m_stratumTasks[1]->m_validNotify && !isVerifyBlocked(1);

    if (m_profile.mode != hc::MODE_LOCKED || m_numCand[1] == 0) {
        m_permille0 = 1000;
        m_balance = 100;
        return PRIMARY;
    }
    if (valid0 && !valid1) { m_dither.acc = 0; m_permille0 = 1000; m_balance = 100; return PRIMARY; }
    if (!valid0 && valid1) { m_dither.acc = 0; m_permille0 = 0; m_balance = 0; return SECONDARY; }
    if (!valid0 && !valid1) { m_dither.acc = 0; return PRIMARY; }

    float total = SYSTEM_MODULE.getCurrentHashrate();
    m_permille0 = hc::lockedSharePermille(effectiveLockGhLocked(), total);
    m_balance = (m_permille0 + 5) / 10;
    return m_dither.pick(m_permille0);
}

uint32_t StratumManagerHC::selectAsicDiff(int pool, uint32_t poolDiff)
{
    bool locked;
    {
        PThreadGuard lock(m_mutex);
        locked = m_profile.mode == hc::MODE_LOCKED && m_numCand[1] > 0;
    }
    if (locked) {
        return StratumManagerDualPool::selectAsicDiff(pool, poolDiff);
    }
    // single pool: same as the stock failover manager
    Board *board = SYSTEM_MODULE.getBoard();
    uint32_t asicMax = board->getAsicMaxDifficulty();
    uint32_t asicMin = board->getAsicMinDifficulty();
    return std::max(std::min(poolDiff, asicMax), asicMin);
}

bool StratumManagerHC::isLockedMode()
{
    PThreadGuard lock(m_mutex);
    return m_profile.mode == hc::MODE_LOCKED && m_numCand[1] > 0;
}

int StratumManagerHC::getActiveSlot(int ch)
{
    PThreadGuard lock(m_mutex);
    return activeSlotLocked(ch);
}

float StratumManagerHC::effectiveLockGhLocked()
{
    if (m_lockGh > 0) return m_lockGh;
    if (m_autoLockGh <= 0) m_autoLockGh = expectedStockGh();
    return m_autoLockGh;
}

float StratumManagerHC::getLockGh()
{
    PThreadGuard lock(m_mutex);
    return effectiveLockGhLocked();
}

int StratumManagerHC::getPermille0()
{
    PThreadGuard lock(m_mutex);
    return m_permille0;
}

void StratumManagerHC::getManagerInfoJson(JsonObject &obj, bool verbose)
{
    StratumManagerDualPool::getManagerInfoJson(obj, verbose);

    PThreadGuard lock(m_mutex);
    JsonArray arr = obj["pools"].as<JsonArray>();
    int i = 0;
    for (JsonObject p : arr) {
        if (i > 1) break;
        int slot = activeSlotLocked(i);
        p["slot"] = slot + 1; // 0 = inactive
        p["hcActive"] = slot >= 0;
        if (verbose) p["active"] = slot >= 0;
        i++;
    }
    JsonObject h = obj["hashchaser"].to<JsonObject>();
    h["mode"] = m_profile.mode;
    h["lockGh"] = effectiveLockGhLocked();
    h["pool1Permille"] = m_permille0;
}

int StratumManagerHC::hcRole(int pool)
{
    if (!isLockedMode()) return 0;
    return pool == 0 ? 1 : 2;
}
