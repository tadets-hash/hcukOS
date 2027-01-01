// hcukOS (HashChaser) beta3 - multi-pool manager (percentage split across pools 1-6)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "stratum_manager_hc.h"
#include "../hashchaser/hc_bfswitch.h"
#include <cstring>
#include "hashchaser/hc_v2fw.h"
#include "../hashchaser/hc_beta5.h"
#include "../hashchaser/hc_profile.h"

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
        m_effFine[ch] = 0;
    }

    // connection n serves pool n (with its dedicated backup as the second candidate)
    for (int sl = 0; sl < hc::NUM_POOLS && sl < STRATUM_MAX_CONN; sl++) {
        if (!((p.onMask >> sl) & 1) || p.centi[sl] == 0) continue;
        // rc9: Block-Found Auto Pool Switch - after a verified block the backup is the main endpoint
        // (candidate 0) and the old main is the backup (candidate 1), so failover still prefers candidate 0.
        if (hc::bf::swapped(sl) && hc::backupUsable(sl)) {
            add(sl, sl, 1);
            add(sl, sl, 0);
        } else {
            add(sl, sl, 0);
            add(sl, sl, 1);
        }
        if (nc[sl]) { m_poolSlot[sl] = sl; m_preset[sl] = p.centi[sl]; } // v2: weights in 0.01 % (redistribute() scales to permille)
    }

    int active = 0;
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        m_fsm[ch].reset(nc[ch], now);
        if (nc[ch]) active++;
        m_selDiff[ch] = 0xffffffffu;
    }
    m_activeCount = active;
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


// rc6 (X-03): SV2 session budget. A connection may run SV2 when fewer than HC_SV2_MAX_SESSIONS OTHER
// connections are configured for SV2 on their current endpoint. Lower connection numbers win.
bool StratumManagerHC::sv2AllowedLocked(int ch)
{
    if (HC_SV2_MAX_SESSIONS >= STRATUM_MAX_CONN) return true;
    int used = 0;
    for (int o = 0; o < STRATUM_MAX_CONN; o++) {
        if (o == ch || m_fsm[o].numCand == 0 || m_fsm[o].offline) continue;
        const Cand &c = m_cand[o][m_fsm[o].candIdx % m_fsm[o].numCand];
        hc::SlotCfg s;
        if (c.backup) hc::loadBackup(c.slot, s); else hc::loadSlot(c.slot, s);
        if (s.protocol == 1 && o < ch) used++;
        hc::freeSlot(s);
    }
    return used < HC_SV2_MAX_SESSIONS;
}

bool StratumManagerHC::reloadConfig(int ch)
{
    if (ch < 0 || ch >= STRATUM_MAX_CONN) return false;
    const hc::ChannelFsm &f = m_fsm[ch];
    if (f.numCand == 0 || f.offline) {
        // inactive / offline connection: empty host keeps the stratum task idle
        m_wantSv2[ch] = false;
        return m_stratumConfig[ch]->assign("", 0, "", "", false, false, STRATUM_V1);
    }
    const Cand &c = m_cand[ch][f.candIdx % f.numCand];
    hc::SlotCfg s;
    if (c.backup) {
        hc::loadBackup(c.slot, s);
    } else {
        hc::loadSlot(c.slot, s);
    }
    // rc6 (X-03): honour the protocol chosen for this endpoint (pool or its backup).
    StratumProtocol proto = STRATUM_V1;
    if (s.protocol == 1) {
        if (sv2AllowedLocked(ch)) {
            proto = STRATUM_V2;
        } else {
            ESP_LOGW(TAG, "connection %d (pool %d%s): SV2 selected but the SV2 session limit (%d) is reached, using SV1",
                     ch + 1, c.slot + 1, c.backup ? " backup" : "", HC_SV2_MAX_SESSIONS);
        }
    }
    m_wantSv2[ch] = s.protocol == 1;
    bool optsChanged = strcmp(m_stratumConfig[ch]->getSv2Auth(), s.sv2Auth ? s.sv2Auth : "") != 0 ||
                       m_stratumConfig[ch]->getSv2RequireAuth() != s.sv2RequireAuth;
    m_stratumConfig[ch]->setSv2Opts(s.sv2Auth, (uint16_t) s.sv2Channel, s.sv2RequireAuth);
    // v2: miner name appended as wallet.name (a user with its own ".worker" is left as typed)
    char *u = hc::v2UserWithName(s.user ? strdup(s.user) : nullptr);
    bool changed = m_stratumConfig[ch]->assign(s.host, s.port, u, s.pass, s.enonceSub, s.tls, proto);
    changed |= m_stratumConfig[ch]->setSuggestDiff(s.suggestDiff); // rc.2 (item 17)
    if (optsChanged && proto == STRATUM_V2) changed = true; // rc6: new SV2 authority key -> reconnect
    free(u);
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
    // v2 final (item 26): a schedule switch that only changes the weights must not drop the pool
    // connections (pool uptime and vardiff carry over). Remember the candidate lists and the
    // failover state of every connection; a connection whose candidate list (pool + backup) is
    // unchanged afterwards keeps its state, and reloadConfig() below only reconnects a connection
    // whose endpoint (host / port / user / password / TLS) really changed.
    Cand oldCand[STRATUM_MAX_CONN][MAX_CAND];
    hc::ChannelFsm oldFsm[STRATUM_MAX_CONN];
    uint32_t oldSelDiff[STRATUM_MAX_CONN];
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        memcpy(oldCand[ch], m_cand[ch], sizeof(m_cand[ch]));
        oldFsm[ch] = m_fsm[ch];
        oldSelDiff[ch] = m_selDiff[ch];
    }
    hc::PoolProfile lim = p;
    if (hc::MAX_POOLS_BOARD < hc::NUM_POOLS) {
        // item 11: pools above the board limit never get a share on this board (stored profile untouched)
        bool cut = false;
        for (int i = hc::MAX_POOLS_BOARD; i < hc::NUM_POOLS; i++) {
            if (((lim.onMask >> i) & 1) || lim.centi[i]) cut = true;
            lim.onMask &= (uint8_t) ~(1u << i);
            lim.centi[i] = 0;
            lim.pct[i] = 0;
        }
        if (cut) {
            int in[hc::NUM_POOLS], out[hc::NUM_POOLS];
            bool on[hc::NUM_POOLS];
            for (int i = 0; i < hc::NUM_POOLS; i++) { in[i] = lim.centi[i]; on[i] = (lim.onMask >> i) & 1; }
            if (hc::normalizeCenti(in, on, hc::NUM_POOLS, out) == 0) {
                for (int i = 0; i < hc::NUM_POOLS; i++) { out[i] = i == 0 ? 10000 : 0; on[i] = i == 0; }
                lim.onMask |= 1;
            }
            for (int i = 0; i < hc::NUM_POOLS; i++) { lim.centi[i] = (uint16_t) out[i]; lim.pct[i] = (uint8_t) ((out[i] + 50) / 100); }
            ESP_LOGW(TAG, "pools above %d are not used on this board; split renormalised", hc::MAX_POOLS_BOARD);
        }
    }
    buildChannels(lim);
    int kept = 0;
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        const hc::ChannelFsm &o = oldFsm[ch];
        hc::ChannelFsm &n = m_fsm[ch];
        if (o.numCand <= 0 || n.numCand <= 0 || o.numCand != n.numCand) continue;
        bool same = true;
        for (int i = 0; i < n.numCand; i++) {
            if (oldCand[ch][i].slot != m_cand[ch][i].slot || oldCand[ch][i].backup != m_cand[ch][i].backup) same = false;
        }
        if (!same) continue;
        if (o.candIdx >= n.numCand) continue;
        // same pool and backup as before: keep candidate (primary / backup), offline state and timers
        int nc = n.numCand;
        n = o;
        n.numCand = nc;
        m_selDiff[ch] = oldSelDiff[ch];
        kept++;
    }
    ESP_LOGI(TAG, "apply profile: %d %d %d %d %d %d %% (on mask 0x%02x), active connections=%d", p.pct[0], p.pct[1],
             p.pct[2], p.pct[3], p.pct[4], p.pct[5], p.onMask, (int) m_activeCount);
    ESP_LOGI(TAG, "apply profile: %d connection(s) keep their state (weights changed in place)", kept);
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

// v2: every pool and every backup has its own coinbase-verify settings (pools 1/2 = stock keys).
// Read without m_mutex (called from the coinbase path); the fields are small ints.
void StratumManagerHC::verifyCfg(int pool, uint16_t *mode, uint16_t *maxFee, bool *force)
{
    *mode = 0;
    *maxFee = 0;
    *force = false;
    if (pool < 0 || pool >= STRATUM_MAX_CONN) return;
    const hc::ChannelFsm &f = m_fsm[pool];
    if (f.numCand == 0 || f.offline) return;
    const Cand c = m_cand[pool][f.candIdx % f.numCand];
    if (c.slot < 0) return;
    *mode = hc::v2VerifyMode(c.slot, c.backup != 0);
    *maxFee = hc::v2VerifyMaxFee(c.slot, c.backup != 0);
    *force = hc::v2VerifyForce(c.slot, c.backup != 0);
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

void StratumManagerHC::computeSharesLocked(bool *live)
{
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) live[ch] = liveLocked(ch);
    if (hc::redistribute(m_preset, live, STRATUM_MAX_CONN, m_eff) == 0) {
        for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) m_eff[ch] = 0;
    }
    if (hc::redistributeTo(m_preset, live, STRATUM_MAX_CONN, 10000, m_effFine) == 0) {
        for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) m_effFine[ch] = 0;
    }
}

int StratumManagerHC::getNextActivePool()
{
    PThreadGuard lock(m_mutex);
    bool live[STRATUM_MAX_CONN];
    computeSharesLocked(live);
    int ch = m_picker.pick(m_effFine, STRATUM_MAX_CONN);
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

int StratumManagerHC::getActiveSlot(int ch)
{
    PThreadGuard lock(m_mutex);
    return activeSlotLocked(ch);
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

bool StratumManagerHC::effSnapshot(int *effPermilleBySlot)
{
    PThreadTimedGuard lock(m_mutex, 200);
    if (!lock.ok()) return false;
    for (int slot = 0; slot < hc::NUM_POOLS; slot++) {
        int ch = channelForSlotLocked(slot);
        effPermilleBySlot[slot] = ch >= 0 ? m_eff[ch] : 0;
    }
    return true;
}

void StratumManagerHC::connectedCallback(int index)
{
    StratumManagerDualPool::connectedCallback(index);
    hc::connEvent(index, true);
}

void StratumManagerHC::disconnectedCallback(int index)
{
    hc::connEvent(index, false);
    StratumManagerDualPool::disconnectedCallback(index);
}

void StratumManagerHC::rejectedShare(int pool)
{
    StratumManagerDualPool::rejectedShare(pool);
    hc::rejectEvent(pool);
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
    // beta4: bounded - the display keeps its previous values when the manager is busy
    PThreadTimedGuard lock(m_mutex, 300);
    if (!lock.ok()) return -1;
    int n = 0;
    for (int ch = 0; ch < STRATUM_MAX_CONN && n < max; ch++) {
        if (m_fsm[ch].numCand == 0) continue;
        LcdPool &o = out[n++];
        o.pool = (int8_t) (m_cand[ch][0].slot + 1);
        o.status = (int8_t) statusLocked(ch);
        o.eff = (int16_t) m_eff[ch];
        o.onBackup = m_fsm[ch].candIdx > 0;
        o.ch = (int8_t) ch;
    }
    return n;
}

bool StratumManagerHC::poolsToJson(JsonArray arr)
{
    // beta4: bounded so a busy manager never stalls an HTTP worker (web UI slow after boot)
    PThreadTimedGuard lock(m_mutex, 500);
    if (!lock.ok()) return false;
    for (int slot = 0; slot < hc::NUM_POOLS; slot++) {
        JsonObject o = arr.add<JsonObject>();
        int ch = channelForSlotLocked(slot);
        int st = statusLocked(ch);
        o["pool"] = slot + 1;
        o["connection"] = ch + 1; // 0 = not used by the current profile
        o["status"] = hc::poolStatusName(st);
        o["statusCode"] = st;
        o["presetPermille"] = ch >= 0 ? (m_preset[ch] + 5) / 10 : 0;
        o["presetCenti"] = ch >= 0 ? m_preset[ch] : 0;
        o["effectiveCenti"] = ch >= 0 ? m_effFine[ch] : 0;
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
            // beta5: connection uptime and the network difficulty of its jobs (block odds)
            o["uptimeS"] = hc::connUptimeS(ch);
            o["networkDifficulty"] = m_networkDifficulty[ch];
            o["coin"] = hc::coinTickerForChannel(ch);
            // v2.1: per-pool live ping RTT and share response latency (ms)
            o["pingMs"] = m_pingTasks[ch] ? m_pingTasks[ch]->get_last_ping_rtt() : 0.0;
            o["shareMs"] = m_lastShareMs[ch]; // beta6: auto-detected / manual ticker ("?" = ambiguous)
            // v2.1.0-rc7: per-slot notify->ASIC switch latency (ms) and stale share %
            {
                auto jm = hc::jobSwitch().metrics(ch);
                o["stale"] = jm.stale;
                o["stalePct"] = (int) (hc::JobSwitchTracker::stalePct(m_accepted[ch], m_rejected[ch], jm.stale) * 100.0 + 0.5) / 100.0;
                o["switchMs"] = (int) (jm.lastMs * 100.0f + 0.5f) / 100.0f;
                o["switchAvgMs"] = (int) (jm.avgMs * 100.0f + 0.5f) / 100.0f;
                o["switchMaxMs"] = (int) (jm.maxMs * 100.0f + 0.5f) / 100.0f;
                o["switchCount"] = jm.switchCount;
            }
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
    return true;
}

void StratumManagerHC::getManagerInfoJson(JsonObject &obj, bool verbose)
{
    StratumManager::getManagerInfoJson(obj, verbose);

    // beta4: bounded (dashboard / system info must not wait behind a busy manager)
    PThreadTimedGuard lock(m_mutex, 500);
    if (!lock.ok()) {
        // keep the shape the stock dashboard / swarm expect (two pool entries)
        JsonArray arr = obj["pools"].to<JsonArray>();
        for (int k = 0; k < 2; k++) {
            JsonObject pool = arr.add<JsonObject>();
            pool["connected"] = m_stratumTasks[k] ? (bool) m_stratumTasks[k]->m_isConnected : false;
            pool["accepted"] = m_accepted[k];
            pool["rejected"] = m_rejected[k];
            pool["bestDiff"] = m_bestSessionDiff[k];
            pool["hcConnection"] = k + 1;
            pool["hcStatus"] = "busy";
        }
        JsonObject h = obj["hashchaser"].to<JsonObject>();
        h["mode"] = "percentage";
        h["busy"] = true;
        return;
    }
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
            pool["activeProtocol"] = (m_stratumConfig[i] && m_stratumConfig[i]->isSV2()) ? 1 : 0;
            pool["encrypted"] = m_stratumConfig[i] ? m_stratumConfig[i]->isTLS() : false;
        }
    }
    JsonObject h = obj["hashchaser"].to<JsonObject>();
    h["mode"] = "percentage";
    h["connections"] = (int) m_activeCount;
}

// rc9: Block-Found Auto Pool Switch helpers
namespace hc {
namespace bf {
// the endpoint that would become main if the slot swapped now (the current backup role)
bool bfOtherEndpoint(int slot, char *host, size_t hl, int *port, bool *configured)
{
    if (slot < 0 || slot >= NUM_SLOTS) return false;
    hc::SlotCfg s;
    bool otherIsBackup = !swapped(slot);
    if (otherIsBackup) hc::loadBackup(slot, s); else hc::loadSlot(slot, s);
    snprintf(host, hl, "%s", s.host ? s.host : "");
    *port = s.port;
    *configured = otherIsBackup ? hc::backupUsable(slot) : (s.enabled && s.host && s.host[0]);
    hc::freeSlot(s);
    return true;
}

void bfApplySwap(int slot)
{
    (void) slot;
    serviceReload(); // re-applies the active profile; the swapped slot reconnects with its new main
}
} // namespace bf
} // namespace hc
