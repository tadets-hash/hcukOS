// HashChaser beta1 - locked primary + overflow multi-pool manager
// SPDX-License-Identifier: GPL-3.0-or-later
// Builds on StratumManagerDualPool from NerdOS (shufps/ESP-Miner-NerdQAxePlus).
#pragma once

#include "stratum_manager_dual_pool.h"
#include "../hashchaser/hc_config.h"
#include "../hashchaser/hc_core.h"

class StratumManagerHC : public StratumManagerDualPool {
  protected:
    hc::PoolProfile m_profile;
    int8_t m_cand[2][1 + hc::MAX_BACKUPS];
    int m_numCand[2] = {0, 0};
    int m_candIdx[2] = {0, 0};
    int64_t m_lastOkUs[2] = {0, 0};
    int64_t m_switchUs[2] = {0, 0};
    float m_lockGh = 0;
    float m_autoLockGh = 0;
    float effectiveLockGhLocked();
    int m_permille0 = 1000;
    hc::Dither m_dither;

    void buildCandidates(const hc::PoolProfile &p);
    int activeSlotLocked(int ch) const;
    void switchCandidateLocked(int ch, int idx, const char *why);

    bool reloadConfig(int index) override;
    void reconnectTimerCallback(int index) override;
    int getPoolMode() override { return 1; } // dashboard renders the dual-pool view

  public:
    StratumManagerHC();

    // apply a pool profile (from base settings or an active schedule)
    void applyProfile(const hc::PoolProfile &p);
    // called every few seconds by the HashChaser service task: per-pool failover
    void supervise();

    int getNextActivePool() override;
    uint32_t selectAsicDiff(int pool, uint32_t poolDiff) override;
    void loadSettings() override;
    void getManagerInfoJson(JsonObject &obj, bool verbose) override;

    bool isLockedMode();
    int hcRole(int pool) override;
    int getActiveSlot(int ch);
    float getLockGh();
    int getPermille0();
    static float expectedStockGh();
};
