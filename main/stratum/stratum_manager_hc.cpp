// hcukOS (HashChaser) beta2 - multi-pool manager (single / locked + overflow / percentage)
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

// a connection that has not delivered valid work for this long fails over to its next candidate
static const int64_t FAILOVER_US = 90LL * 1000000LL;

StratumManagerHC::StratumManagerHC() : StratumManagerDualPool()
{
    m_numConn = STRATUM_MAX_CONN;
    for (int i = 0; i < STRATUM_MAX_CONN; i++) m_poolSlot[i] = -1;
    // Nothing heavy here: this runs on the small main-task stack before the display is up. The NVS
    // profile is loaded by the first loadSettings() call, which main.cpp makes after the display, WiFi
    // and web server have started (beta1 field report: a bad multi-pool start must never take the
    // LCD and web UI down with it).
    ESP_LOGI(TAG, "hcukOS multi-pool manager created (profile loaded after network start)");
}

float StratumManagerHC::expectedStockGh()
{
    Board *board = SYSTEM_MODULE.getBoard();
    if (!board || !board->getAsics()) return 0;
    // GH/s = MHz * small cores * asics / 1000
    return (float) board->getDefaultAsicFrequency() * (float) board->getAsics()->getSmallCoreCount() *
           (float) board->getAsicCount() / 1000.0f;
}

static bool slotUsable(int slot)
{
    if (slot < 0 || slot >= hc::NUM_SLOTS) return false;
    hc::SlotCfg s;
    hc::loadSlot(slot, s);
    bool usable = s.enabled && s.host && s.host[0];
    hc::freeSlot(s);
    return usable;
}

void StratumManagerHC::buildChannels(const hc::PoolProfile &p)
{
    m_profile = p;
    m_gen++;
    int64_t now = esp_timer_get_time();
    int nc[STRATUM_MAX_CONN] = {0};

    auto add = [&](int ch, int8_t slot, uint8_t backup) {
        if (slot < 0 || slot >= hc::NUM_SLOTS || nc[ch] >= MAX_CAND) return;
        for (int i = 0; i < nc[ch]; i++) {
            if (m_cand[ch][i].slot == slot && m_cand[ch][i].backup == backup) return;
        }
        bool usable = backup ? hc::backupUsable(slot) : slotUsable(slot);
        if (!usable) return;
        m_cand[ch][nc[ch]++] = Cand{slot, backup};
    };

    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        m_poolSlot[ch] = -1;
        m_preset[ch] = 0;
        m_eff[ch] = 0;
    }

    if (p.mode == hc::MODE_PERCENT) {
        // connection n serves pool n
        for (int s = 0; s < hc::NUM_POOLS && s < STRATUM_MAX_CONN; s++) {
            if (!((p.onMask >> s) & 1) || p.pct[s] == 0) continue;
            add(s, s, 0);
            add(s, s, 1);
            if (nc[s]) { m_poolSlot[s] = s; m_preset[s] = p.pct[s] * 10; }
        }
    } else {
        add(0, p.primary, 0);
        add(0, p.primary, 1);
        for (int i = 0; i < hc::MAX_BACKUPS; i++) add(0, p.pBackups[i], 0);
        if (nc[0]) { m_poolSlot[0] = p.primary; m_preset[0] = 1000; }
        if (p.mode == hc::MODE_LOCKED && p.overflow >= 0 && p.overflow != p.primary) {
            add(1, p.overflow, 0);
            add(1, p.overflow, 1);
            for (int i = 0; i < hc::MAX_BACKUPS; i++) add(1, p.oBackups[i], 0);
            if (nc[1]) { m_poolSlot[1] = p.overflow; m_preset[1] = 0; } // set at dispatch from the lock
        }
    }

    int active = 0;
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        m_fsm[ch].reset(nc[ch], now);
        if (nc[ch]) active++;
        m_selDiff[ch] = 0xffffffffu;
    }
    m_activeCount = active;
    m_lockGh = p.lockGh; // 0 = auto, resolved at dispatch time (ASICs may not be initialised yet)
    m_picker.reset();
}

int StratumManagerHC::activeSlotLocked(int ch) const
{
    if (ch < 0 || ch >= STRATUM_MAX_CONN || m_fsm[ch].numCand == 0) return -1;
    return m_cand[ch][m_fsm[ch].candIdx % m_fsm[ch].numCand].slot;
}

int StratumManagerHC::channelForSlotLocked(int slot) const
{
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        if (m_poolSlot[ch] == slot && m_fsm[ch].numCand > 0) return ch;
    }
    return -1;
}

bool StratumManagerHC::reloadConfig(int ch)
{
    if (ch < 0 || ch >= STRATUM_MAX_CONN) return false;
    const hc::ChannelFsm &f = m_fsm[ch];
    if (f.numCand == 0 || f.offline) {
        // inactive / offline connection: empty host keeps the stratum task idle
        return m_stratumConfig[ch]->assign("", 0, "", "", false, false, STRATUM_V1);
    }
    const Cand &c = m_cand[ch][f.candIdx % f.numCand];
    hc::SlotCfg s;
    if (c.backup) {
        hc::loadBackup(c.slot, s);
    } else {
        hc::loadSlot(c.slot, s);
        if (s.protocol != 0) {
            ESP_LOGW(TAG, "pool %d uses SV2, hcukOS multi-pool connects with SV1", c.slot + 1);
        }
    }
    bool changed = m_stratumConfig[ch]->assign(s.host, s.port, s.user, s.pass, s.enonceSub, s.tls, STRATUM_V1);
    hc::freeSlot(s);
    return changed;
}

void StratumManagerHC::applyEndpointLocked(int ch)
{
    m_selDiff[ch] = 0xffffffffu;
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

void StratumManagerHC::applyProfile(const hc::PoolProfile &p)
{
    PThreadGuard lock(m_mutex);
    buildChannels(p);
    static const char *modes[] = {"single", "locked+overflow", "percentage"};
    ESP_LOGI(TAG, "apply profile: mode=%s lock=%.1fGH/s active connections=%d", modes[p.mode % 3], m_lockGh,
             (int) m_activeCount);
    StratumManager::loadSettings(false);
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        if (m_stratumTasks[ch] && m_fsm[ch].numCand == 0) {
            m_stratumTasks[ch]->m_validNotify = false;
        }
    }
}

void StratumManagerHC::setRecheckMinutes(int minutes)
{
    PThreadGuard lock(m_mutex);
    m_recheckUs = (int64_t) hc::clampRecheckMin(minutes) * 60LL * 1000000LL;
}

void StratumManagerHC::loadSettings()
{
    // settings saved on the stock page (slots 1/2) or the pools page
    hc::PoolProfile p;
    bool loaded;
    {
        PThreadGuard lock(m_mutex);
        p = m_profile;
        loaded = m_loaded;
    }
    if (!loaded) {
        hc::HcState *st = new hc::HcState(); // heap: holds all schedules
        hc::loadState(*st);
        p = st->base;
        int rchk = st->recheckMin;
        delete st;
        PThreadGuard lock(m_mutex);
        m_recheckUs = (int64_t) hc::clampRecheckMin(rchk) * 60LL * 1000000LL;
        m_loaded = true;
    }
    applyProfile(p);
}

void StratumManagerHC::switchCandidateLocked(int ch, int idx, const char *why)
{
    hc::ChannelFsm &f = m_fsm[ch];
    if (f.numCand == 0) return;
    int64_t now = esp_timer_get_time();
    const Cand from = m_cand[ch][f.candIdx % f.numCand];
    bool wasOffline = f.offline;
    f.switchTo(idx, now);
    const Cand to = m_cand[ch][f.candIdx];
    ESP_LOGW(TAG, "connection %d: %s, %s%d%s -> pool %d%s", ch + 1, why, wasOffline ? "offline, " : "pool ", from.slot + 1,
             from.backup ? " backup" : "", to.slot + 1, to.backup ? " backup" : "");
    applyEndpointLocked(ch);
}

void StratumManagerHC::goOfflineLocked(int ch)
{
    hc::ChannelFsm &f = m_fsm[ch];
    f.goOffline(esp_timer_get_time());
    ESP_LOGW(TAG, "connection %d (pool %d): no live endpoint, share redistributed; recheck in %d min", ch + 1,
             m_poolSlot[ch] + 1, (int) (m_recheckUs / 60000000LL));
    if (m_stratumTasks[ch]) m_stratumTasks[ch]->m_validNotify = false;
    applyEndpointLocked(ch); // empty host: the stratum task disconnects and idles
}

bool StratumManagerHC::liveLocked(int ch)
{
    return m_fsm[ch].numCand > 0 && !m_fsm[ch].offline && m_stratumTasks[ch] && m_stratumTasks[ch]->m_validNotify &&
           !isVerifyBlocked(ch);
}

int StratumManagerHC::supervise(hc::ProbeReq *probes, int maxProbes)
{
    PThreadGuard lock(m_mutex);
    int64_t now = esp_timer_get_time();
    int np = 0;
    bool live[STRATUM_MAX_CONN];
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) live[ch] = liveLocked(ch);

    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        hc::ChannelFsm &f = m_fsm[ch];
        if (f.numCand == 0 || !m_stratumTasks[ch]) continue;
        bool ok = m_stratumTasks[ch]->m_isConnected && live[ch];
        bool othersLive = false;
        for (int o = 0; o < STRATUM_MAX_CONN; o++) {
            if (o != ch && live[o]) othersLive = true;
        }
        int target = 0;
        hc::ChannelFsm::Action a = f.step(now, ok, othersLive, FAILOVER_US, m_recheckUs, target);
        switch (a) {
        case hc::ChannelFsm::SWITCH:
            switchCandidateLocked(ch, target, f.offline ? "no other live pool, waking up" : "no valid work, failing over");
            break;
        case hc::ChannelFsm::GO_OFFLINE:
            goOfflineLocked(ch);
            live[ch] = false;
            break;
        case hc::ChannelFsm::PROBE_PRIMARY:
        case hc::ChannelFsm::PROBE_ALL: {
            if (np >= maxProbes) break;
            hc::ProbeReq &r = probes[np];
            r.ch = ch;
            r.gen = m_gen;
            r.all = a == hc::ChannelFsm::PROBE_ALL;
            r.n = 0;
            int cnt = r.all ? f.numCand : 1;
            for (int i = 0; i < cnt; i++) {
                hc::SlotCfg s;
                if (m_cand[ch][i].backup) hc::loadBackup(m_cand[ch][i].slot, s);
                else hc::loadSlot(m_cand[ch][i].slot, s);
                snprintf(r.host[r.n], sizeof(r.host[0]), "%s", s.host ? s.host : "");
                r.port[r.n] = (uint16_t) s.port;
                r.n++;
                hc::freeSlot(s);
            }
            np++;
            break;
        }
        default:
            break;
        }
    }
    return np;
}

void StratumManagerHC::probeResult(int ch, uint32_t gen, int reachable)
{
    PThreadGuard lock(m_mutex);
    if (ch < 0 || ch >= STRATUM_MAX_CONN || gen != m_gen) return; // profile changed meanwhile
    hc::ChannelFsm &f = m_fsm[ch];
    if (reachable < 0 || reachable >= f.numCand) {
        ESP_LOGI(TAG, "connection %d (pool %d): recheck, still unreachable", ch + 1, m_poolSlot[ch] + 1);
        return;
    }
    if (f.offline) {
        switchCandidateLocked(ch, reachable, "recheck: reachable again, restoring share");
    } else if (reachable == 0 && f.candIdx != 0) {
        switchCandidateLocked(ch, 0, "recheck: pool is back, leaving backup");
    }
}

void StratumManagerHC::reconnectTimerCallback(int index)
{
    PThreadGuard lock(m_mutex);
    if (isVerifyBlocked(index)) return;
    m_stratumTasks[index]->connect();
}

float StratumManagerHC::effectiveLockGhLocked()
{
    if (m_lockGh > 0) return m_lockGh;
    if (m_autoLockGh <= 0) m_autoLockGh = expectedStockGh();
    return m_autoLockGh;
}

void StratumManagerHC::computeSharesLocked(bool *live)
{
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) live[ch] = liveLocked(ch);
    if (m_profile.mode == hc::MODE_LOCKED && m_fsm[1].numCand > 0) {
        float total = SYSTEM_MODULE.getCurrentHashrate();
        m_preset[0] = hc::lockedSharePermille(effectiveLockGhLocked(), total);
        m_preset[1] = 1000 - m_preset[0];
    }
    if (hc::redistribute(m_preset, live, STRATUM_MAX_CONN, m_eff) == 0) {
        for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) m_eff[ch] = 0;
    }
}

int StratumManagerHC::getNextActivePool()
{
    PThreadGuard lock(m_mutex);
    bool live[STRATUM_MAX_CONN];
    computeSharesLocked(live);
    int ch = m_picker.pick(m_eff, STRATUM_MAX_CONN);
    if (ch < 0) {
        // nobody has work: return the first configured connection (job creation skips invalid work)
        for (int i = 0; i < STRATUM_MAX_CONN; i++) {
            if (m_fsm[i].numCand > 0) return i;
        }
        return 0;
    }
    m_balance = (m_eff[0] + 5) / 10; // stock dual-pool field (compat ping index / difficulty)
    return ch;
}

uint32_t StratumManagerHC::selectAsicDiff(int pool, uint32_t poolDiff)
{
    // NOTE: called with the job mutex held -> must not take m_mutex (lock order)
    if (m_activeCount > 1) {
        return StratumManagerDualPool::selectAsicDiff(pool, poolDiff);
    }
    // single connection: same as the stock failover manager
    Board *board = SYSTEM_MODULE.getBoard();
    uint32_t asicMax = board->getAsicMaxDifficulty();
    uint32_t asicMin = board->getAsicMinDifficulty();
    return std::max(std::min(poolDiff, asicMax), asicMin);
}

bool StratumManagerHC::isLockedMode()
{
    PThreadGuard lock(m_mutex);
    return m_profile.mode == hc::MODE_LOCKED && m_fsm[1].numCand > 0;
}

int StratumManagerHC::getMode()
{
    PThreadGuard lock(m_mutex);
    return m_profile.mode;
}

int StratumManagerHC::getActiveSlot(int ch)
{
    PThreadGuard lock(m_mutex);
    return activeSlotLocked(ch);
}

float StratumManagerHC::getLockGh()
{
    PThreadGuard lock(m_mutex);
    return effectiveLockGhLocked();
}

int StratumManagerHC::getPermille0()
{
    PThreadGuard lock(m_mutex);
    return m_eff[0];
}

int StratumManagerHC::getActivePoolBalance(int pool)
{
    PThreadGuard lock(m_mutex);
    if (pool < 0 || pool >= STRATUM_MAX_CONN) return 0;
    return (m_eff[pool] + 5) / 10;
}

float StratumManagerHC::getActivePoolHashrate(int pool)
{
    int permille;
    {
        PThreadGuard lock(m_mutex);
        permille = (pool >= 0 && pool < STRATUM_MAX_CONN) ? m_eff[pool] : 0;
    }
    return SYSTEM_MODULE.getCurrentHashrate() * (float) permille / 1000.0f;
}

int StratumManagerHC::getCompatPingPoolIndex()
{
    int best = 0;
    for (int ch = 1; ch < STRATUM_MAX_CONN; ch++) {
        if (m_eff[ch] > m_eff[best]) best = ch;
    }
    return best;
}

uint32_t StratumManagerHC::getPoolDifficulty()
{
    return m_poolDifficulty[getCompatPingPoolIndex()];
}

double StratumManagerHC::getNetworkDifficulty()
{
    return m_networkDifficulty[getCompatPingPoolIndex()];
}

int StratumManagerHC::statusLocked(int ch)
{
    if (ch < 0 || ch >= STRATUM_MAX_CONN) return hc::ST_IDLE;
    const hc::ChannelFsm &f = m_fsm[ch];
    if (f.numCand == 0) return hc::ST_IDLE;
    if (f.offline) return hc::ST_REDISTRIBUTED;
    bool ok = m_stratumTasks[ch] && m_stratumTasks[ch]->m_isConnected && liveLocked(ch);
    if (ok) return f.candIdx == 0 ? hc::ST_ONLINE : hc::ST_ON_BACKUP;
    return f.everOk || f.candIdx > 0 ? hc::ST_OFFLINE : hc::ST_CONNECTING;
}

int StratumManagerHC::slotStatus(int slot, int *effPermille, bool *onBackup)
{
    PThreadGuard lock(m_mutex);
    int ch = channelForSlotLocked(slot);
    if (effPermille) *effPermille = ch >= 0 ? m_eff[ch] : 0;
    if (onBackup) *onBackup = ch >= 0 && m_fsm[ch].candIdx > 0;
    return statusLocked(ch);
}

int StratumManagerHC::displayChannels(int *out, int max)
{
    PThreadGuard lock(m_mutex);
    int n = 0;
    for (int ch = 0; ch < STRATUM_MAX_CONN && n < max; ch++) {
        if (m_fsm[ch].numCand > 0) out[n++] = ch;
    }
    if (n == 0 && max > 0) out[n++] = 0;
    return n;
}

int StratumManagerHC::lcdSnapshot(LcdPool *out, int max)
{
    PThreadGuard lock(m_mutex);
    int n = 0;
    for (int ch = 0; ch < STRATUM_MAX_CONN && n < max; ch++) {
        if (m_fsm[ch].numCand == 0) continue;
        LcdPool &o = out[n++];
        o.pool = (int8_t) (m_cand[ch][0].slot + 1);
        o.status = (int8_t) statusLocked(ch);
        o.eff = (int16_t) m_eff[ch];
        o.onBackup = m_fsm[ch].candIdx > 0;
        o.role = m_profile.mode == hc::MODE_PERCENT ? 3 : (m_profile.mode == hc::MODE_LOCKED ? (ch == 0 ? 1 : 2) : 0);
    }
    return n;
}

void StratumManagerHC::poolsToJson(JsonArray arr)
{
    PThreadGuard lock(m_mutex);
    for (int slot = 0; slot < hc::NUM_POOLS; slot++) {
        JsonObject o = arr.add<JsonObject>();
        int ch = channelForSlotLocked(slot);
        int st = statusLocked(ch);
        o["pool"] = slot + 1;
        o["connection"] = ch + 1; // 0 = not used by the current profile
        o["status"] = hc::poolStatusName(st);
        o["statusCode"] = st;
        o["presetPermille"] = ch >= 0 ? m_preset[ch] : 0;
        o["effectivePermille"] = ch >= 0 ? m_eff[ch] : 0;
        o["gh"] = ch >= 0 ? SYSTEM_MODULE.getCurrentHashrate() * (float) m_eff[ch] / 1000.0f : 0;
        if (ch >= 0) {
            const hc::ChannelFsm &f = m_fsm[ch];
            const Cand &c = m_cand[ch][f.candIdx % f.numCand];
            o["onBackup"] = f.candIdx > 0;
            o["endpointPool"] = c.slot + 1;
            o["endpointBackup"] = c.backup != 0;
            o["host"] = m_stratumConfig[ch] ? m_stratumConfig[ch]->getHost() : "";
            o["connected"] = m_stratumTasks[ch] ? (bool) m_stratumTasks[ch]->m_isConnected : false;
            o["accepted"] = m_accepted[ch];
            o["rejected"] = m_rejected[ch];
            o["poolDifficulty"] = m_poolDifficulty[ch];
            o["bestDiff"] = m_bestSessionDiff[ch];
            int64_t now = esp_timer_get_time();
            if (f.offline) {
                int64_t next = f.lastProbeUs + m_recheckUs - now;
                o["offlineForS"] = (int) ((now - f.offlineSinceUs) / 1000000LL);
                o["nextRecheckS"] = (int) (next > 0 ? next / 1000000LL : 0);
            } else if (f.candIdx > 0) {
                int64_t next = f.lastProbeUs + m_recheckUs - now;
                o["nextRecheckS"] = (int) (next > 0 ? next / 1000000LL : 0);
            }
        }
    }
}

void StratumManagerHC::getManagerInfoJson(JsonObject &obj, bool verbose)
{
    StratumManager::getManagerInfoJson(obj, verbose);

    PThreadGuard lock(m_mutex);
    // stock dashboard / swarm expect two pool entries: report the first two active connections
    int shown[2] = {0, 1};
    int n = 0;
    for (int ch = 0; ch < STRATUM_MAX_CONN && n < 2; ch++) {
        if (m_fsm[ch].numCand > 0) shown[n++] = ch;
    }
    if (n == 1) shown[1] = shown[0] == 1 ? 0 : 1;
    JsonArray arr = obj["pools"].to<JsonArray>();
    for (int k = 0; k < 2; k++) {
        int i = shown[k];
        JsonObject pool = arr.add<JsonObject>();
        bool active = m_fsm[i].numCand > 0 && !m_fsm[i].offline;
        pool["connected"] = m_stratumTasks[i] ? (bool) m_stratumTasks[i]->m_isConnected : false;
        pool["poolDifficulty"] = m_poolDifficulty[i];
        pool["networkDifficulty"] = m_networkDifficulty[i];
        pool["poolDiffErr"] = m_poolDiffErr[i];
        pool["accepted"] = m_accepted[i];
        pool["rejected"] = m_rejected[i];
        pool["pingRtt"] = m_pingTasks[i] ? m_pingTasks[i]->get_last_ping_rtt() : 0;
        pool["pingLoss"] = m_pingTasks[i] ? m_pingTasks[i]->get_recent_ping_loss() : 0;
        pool["bestDiff"] = m_bestSessionDiff[i];
        int slot = activeSlotLocked(i);
        pool["slot"] = slot + 1; // 0 = inactive
        pool["hcActive"] = active;
        pool["hcConnection"] = i + 1;
        pool["hcStatus"] = hc::poolStatusName(statusLocked(i));
        pool["host"] = m_stratumConfig[i] ? m_stratumConfig[i]->getHost() : "";
        pool["port"] = m_stratumConfig[i] ? m_stratumConfig[i]->getPort() : 0;
        pool["user"] = m_stratumConfig[i] ? m_stratumConfig[i]->getUser() : "";
        if (verbose) {
            pool["active"] = active;
            pool["verifyBlocked"] = getVerifyBlockedReason(i) ? getVerifyBlockedReason(i) : "";
            pool["activeProtocol"] = 0;
            pool["encrypted"] = m_stratumConfig[i] ? m_stratumConfig[i]->isTLS() : false;
        }
    }
    JsonObject h = obj["hashchaser"].to<JsonObject>();
    h["mode"] = m_profile.mode;
    h["overflowOn"] = m_profile.mode == hc::MODE_LOCKED;
    h["lockGh"] = effectiveLockGhLocked();
    h["pool1Permille"] = m_eff[0];
    h["connections"] = (int) m_activeCount;
}

int StratumManagerHC::hcRole(int pool)
{
    // -1 = not hcukOS, 0 = single, 1 = locked pool 1, 2 = overflow, 3 = percentage pool
    int mode = getMode();
    if (mode == hc::MODE_PERCENT) return 3;
    if (!isLockedMode()) return 0;
    return pool == 0 ? 1 : 2;
}
