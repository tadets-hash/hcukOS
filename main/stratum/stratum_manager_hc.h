// hcukOS (HashChaser) beta3 - multi-pool manager: weighted job dispatch across pools 1-6 by
// percentage (one pool at 100 % = stock-like single pool). Every pool can have a dedicated backup; a pool without a live backup is taken offline and its
// share is redistributed proportionally to the live pools, rechecked every N minutes.
// SPDX-License-Identifier: GPL-3.0-or-later
// Builds on StratumManagerDualPool from NerdOS (shufps/ESP-Miner-NerdQAxePlus).
#pragma once

#include "stratum_manager_dual_pool.h"
#include "../hashchaser/hc_config.h"
#include "../hashchaser/hc_core.h"

// rc6 (X-03): max simultaneous SV2 sessions in multi-pool mode (see release notes for the RAM budget)
#ifndef HC_SV2_MAX_SESSIONS
#define HC_SV2_MAX_SESSIONS 6
#endif

namespace hc {
// a reachability probe the HashChaser service runs outside of the manager lock
struct ProbeReq {
    int ch = -1;
    uint32_t gen = 0;
    bool all = false;           // false: probe candidate 0 only
    int n = 0;
    char host[2][64];
    uint16_t port[2];
};
} // namespace hc

class StratumManagerHC : public StratumManagerDualPool {
  public:
    static const int MAX_CAND = 2; // pool, its dedicated backup

  protected:
    struct Cand {
        int8_t slot;
        uint8_t backup; // 1 = dedicated backup endpoint of `slot`
    };

    hc::PoolProfile m_profile;
    Cand m_cand[STRATUM_MAX_CONN][MAX_CAND];
    hc::ChannelFsm m_fsm[STRATUM_MAX_CONN];
    int8_t m_poolSlot[STRATUM_MAX_CONN];   // pool (slot) served by a connection, -1 = idle
    int m_preset[STRATUM_MAX_CONN] = {0};  // preset share of the active connections (v2: 0.01 % units)
    int m_eff[STRATUM_MAX_CONN] = {0};     // effective share (permille) after redistribution
    int m_effFine[STRATUM_MAX_CONN] = {0}; // v2: the same in 0.01 % steps (sums to 10000), drives the job picker
    volatile int m_activeCount = 0;
    bool m_loaded = false; // NVS profile loaded (deferred until after display/WiFi/web start)
    uint32_t m_gen = 0;
    int64_t m_recheckUs = 15LL * 60LL * 1000000LL;
    hc::WeightedPicker m_picker;

    void buildChannels(const hc::PoolProfile &p);
    void computeSharesLocked(bool *liveOut);
    bool liveLocked(int ch);
    int activeSlotLocked(int ch) const;
    void switchCandidateLocked(int ch, int idx, const char *why);
    void goOfflineLocked(int ch);
    void applyEndpointLocked(int ch);
    int statusLocked(int ch);
    int channelForSlotLocked(int slot) const;
    bool sv2AllowedLocked(int ch);
    bool m_wantSv2[STRATUM_MAX_CONN] = {false}; // endpoint asks for SV2

    bool reloadConfig(int index) override;
    void verifyCfg(int pool, uint16_t *mode, uint16_t *maxFee, bool *force) override;
    // beta5: per-connection uptime, reject events (chart), templates dropped on disconnect
    void connectedCallback(int index) override;
    void disconnectedCallback(int index) override;
    void rejectedShare(int pool) override;
    void reconnectTimerCallback(int index) override;
    int getPoolMode() override { return 1; } // dashboard renders the dual-pool view

  public:
    StratumManagerHC();

    // apply a pool profile (from base settings or an active schedule)
    void applyProfile(const hc::PoolProfile &p);
    void setRecheckMinutes(int minutes);
    // called every few seconds by the HashChaser service task. Fills `probes` with
    // reachability checks to run without the lock (returns the count).
    int supervise(hc::ProbeReq *probes, int maxProbes);
    // result of a probe: reachable candidate index or -1
    void probeResult(int ch, uint32_t gen, int reachableCand);

    int getNextActivePool() override;
    uint32_t selectAsicDiff(int pool, uint32_t poolDiff) override;
    void loadSettings() override;
    void getManagerInfoJson(JsonObject &obj, bool verbose) override;
    int getActivePoolBalance(int pool) override;
    float getActivePoolHashrate(int pool) override;
    uint32_t getPoolDifficulty() override;
    double getNetworkDifficulty() override;
    int getCompatPingPoolIndex() override;

    int getActiveSlot(int ch);
    // LCD: connections to cycle through (returns count, fills channels)
    int displayChannels(int *out, int max);
    // per pool (slot) status for API / LCD
    bool poolsToJson(JsonArray arr); // false: manager busy (timed lock)
    int slotStatus(int slot, int *effPermille, bool *onBackup);
    // beta5: effective share (permille) of every configured pool, timed lock (false = busy)
    bool effSnapshot(int *effPermilleBySlot);
    // LCD pools screen: one entry per connection used by the current profile
    struct LcdPool {
        int8_t pool;     // 1..6 (the pool the connection is configured for)
        int8_t status;   // hc::PoolStatus
        int16_t eff;     // effective share, permille
        bool onBackup;
        int8_t ch;       // v2: connection index
    };
    int lcdSnapshot(LcdPool *out, int max);
    bool isHcManager() const override { return true; }
};
