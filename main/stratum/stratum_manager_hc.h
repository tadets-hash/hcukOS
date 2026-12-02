// hcukOS (HashChaser) beta2 - multi-pool manager
//   single            : pool 1 + backups (stock-like)
//   locked + overflow : pool 1 gets a fixed hashrate, the rest goes to the overflow pool (overflow ON)
//   percentage        : weighted job dispatch across pools 1-6 (overflow OFF)
// Every pool can have a dedicated backup; a pool without a live backup is taken offline and its
// share is redistributed proportionally to the live pools, rechecked every N minutes.
// SPDX-License-Identifier: GPL-3.0-or-later
// Builds on StratumManagerDualPool from NerdOS (shufps/ESP-Miner-NerdQAxePlus).
#pragma once

#include "stratum_manager_dual_pool.h"
#include "../hashchaser/hc_config.h"
#include "../hashchaser/hc_core.h"

namespace hc {
// a reachability probe the HashChaser service runs outside of the manager lock
struct ProbeReq {
    int ch = -1;
    uint32_t gen = 0;
    bool all = false;           // false: probe candidate 0 only
    int n = 0;
    char host[2 + MAX_BACKUPS][64];
    uint16_t port[2 + MAX_BACKUPS];
};
} // namespace hc

class StratumManagerHC : public StratumManagerDualPool {
  public:
    static const int MAX_CAND = 2 + hc::MAX_BACKUPS; // pool, dedicated backup, legacy backup slots

  protected:
    struct Cand {
        int8_t slot;
        uint8_t backup; // 1 = dedicated backup endpoint of `slot`
    };

    hc::PoolProfile m_profile;
    Cand m_cand[STRATUM_MAX_CONN][MAX_CAND];
    hc::ChannelFsm m_fsm[STRATUM_MAX_CONN];
    int8_t m_poolSlot[STRATUM_MAX_CONN];   // pool (slot) served by a connection, -1 = idle
    int m_preset[STRATUM_MAX_CONN] = {0};  // preset share (permille) of the active connections
    int m_eff[STRATUM_MAX_CONN] = {0};     // effective share (permille) after redistribution
    volatile int m_activeCount = 0;
    bool m_loaded = false; // NVS profile loaded (deferred until after display/WiFi/web start)
    uint32_t m_gen = 0;
    int64_t m_recheckUs = 15LL * 60LL * 1000000LL;
    hc::WeightedPicker m_picker;
    float m_lockGh = 0;
    float m_autoLockGh = 0;

    float effectiveLockGhLocked();
    void buildChannels(const hc::PoolProfile &p);
    void computeSharesLocked(bool *liveOut);
    bool liveLocked(int ch);
    int activeSlotLocked(int ch) const;
    void switchCandidateLocked(int ch, int idx, const char *why);
    void goOfflineLocked(int ch);
    void applyEndpointLocked(int ch);
    int statusLocked(int ch);
    int channelForSlotLocked(int slot) const;

    bool reloadConfig(int index) override;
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

    bool isLockedMode();
    int getMode();
    int hcRole(int pool) override;
    int getActiveSlot(int ch);
    float getLockGh();
    int getPermille0();
    // LCD: connections to cycle through (returns count, fills channels)
    int displayChannels(int *out, int max);
    // per pool (slot) status for API / LCD
    void poolsToJson(JsonArray arr);
    int slotStatus(int slot, int *effPermille, bool *onBackup);
    // LCD pools screen: one entry per connection used by the current profile
    struct LcdPool {
        int8_t pool;     // 1..6 (the pool the connection is configured for)
        int8_t status;   // hc::PoolStatus
        int16_t eff;     // effective share, permille
        bool onBackup;
        int8_t role;     // 0 single, 1 locked, 2 overflow, 3 percentage
    };
    int lcdSnapshot(LcdPool *out, int max);
    bool isHcManager() const override { return true; }
    static float expectedStockGh();
};
