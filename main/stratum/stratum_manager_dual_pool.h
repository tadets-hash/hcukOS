#pragma once

#include "stratum_manager.h"
#include "utils.h"

class StratumManagerDualPool : public StratumManager {
    friend StratumTaskBase; ///< Allows StratumTaskBase to access private members

  protected:
    int m_balance = 50;
    int32_t m_error_accum = 0;

    uint64_t m_accepted[STRATUM_MAX_CONN]{};
    uint64_t m_rejected[STRATUM_MAX_CONN]{};
    uint64_t m_bestSessionDiff[STRATUM_MAX_CONN]{};
    bool m_poolDiffErr[STRATUM_MAX_CONN]{};
    uint32_t m_poolDifficulty[STRATUM_MAX_CONN]{0};
    double m_networkDifficulty[STRATUM_MAX_CONN]{0};
    // last pool difficulty per connection used for the shared ASIC difficulty (0xffffffff = none)
    uint32_t m_selDiff[STRATUM_MAX_CONN] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};

    uint64_t maxBestSession() const {
        uint64_t m = 0;
        for (int i = 0; i < m_numConn; i++) m = std::max(m, m_bestSessionDiff[i]);
        return m;
    }

    virtual void reconnectTimerCallback(int index);
    virtual void connectedCallback(int index);
    virtual void disconnectedCallback(int index);

    virtual bool acceptsNotifyFrom(int pool);

    virtual void setPoolDifficulty(int pool, uint32_t diff) {
        m_poolDifficulty[cidx(pool)] = diff;
    };

    virtual void setNetworkDifficulty(int pool, uint32_t nbits) {
        if (pool >= 0 && pool < STRATUM_MAX_CONN && nbits != 0) {
            m_networkDifficulty[pool] = calculateNetworkDifficulty(nbits);
        }
    }

    virtual void acceptedShare(int pool)
    {
        m_accepted[cidx(pool)]++;
    }

    virtual void rejectedShare(int pool)
    {
        m_rejected[cidx(pool)]++;
    }

    virtual int getPoolMode() {
        return 1;
    }


  public:
    StratumManagerDualPool();

    bool getPoolDiffErr(int i) {
        if (i < 0 || i >= STRATUM_MAX_CONN) {
            return false;
        }
        return m_poolDiffErr[i];
    }

    // copies the host: the config string is freed when the settings are reloaded
    virtual void getPoolHost(int pool, char *dst, size_t len);
    virtual int getPoolPort(int pool);

    virtual uint32_t selectAsicDiff(int pool, uint32_t poolDiff);

    virtual int getNextActivePool();

    bool isDualPool() const override { return true; }

    virtual void checkForBestDiff(int pool, double diff, uint32_t nbits);

    virtual void getManagerInfoJson(JsonObject &obj, bool verbose);

    virtual void loadSettings();
    virtual void saveSettings(const JsonDocument &doc);

    virtual uint64_t getSharesAccepted(int pool);
    virtual uint64_t getSharesRejected(int pool);

    virtual float getActivePoolHashrate(int pool);
    virtual int getActivePoolBalance(int pool);

    // aggregated
    virtual uint64_t getSharesAccepted() {
        uint64_t n = 0;
        for (int i = 0; i < m_numConn; i++) n += m_accepted[i];
        return n;
    }

    virtual uint64_t getSharesRejected() {
        uint64_t n = 0;
        for (int i = 0; i < m_numConn; i++) n += m_rejected[i];
        return n;
    }

    virtual uint32_t getPoolDifficulty() {
        return (m_balance >= 50) ? m_poolDifficulty[0] : m_poolDifficulty[1];
    };

    virtual double getNetworkDifficulty() {
        return (m_balance >= 50) ? m_networkDifficulty[0] : m_networkDifficulty[1];
    }

    virtual void resetPoolSessionStats(int pool) override {
        StratumManager::resetPoolSessionStats(pool);
        pool = cidx(pool);
        m_accepted[pool] = 0;
        m_rejected[pool] = 0;
        m_bestSessionDiff[pool] = 0;
        suffixString(maxBestSession(), m_bestSessionDiffString, DIFF_STRING_SIZE, 0);
        if (m_stratumTasks[pool]) m_stratumTasks[pool]->m_poolErrors = 0;
    }

    virtual void resetSessionBest() override {
        PThreadGuard lock(m_mutex);
        for (int i = 0; i < STRATUM_MAX_CONN; i++) m_bestSessionDiff[i] = 0;
        suffixString(0, m_bestSessionDiffString, DIFF_STRING_SIZE, 0);
    }

    virtual void resetSessionStats() override {
        PThreadGuard lock(m_mutex);
        for (int i = 0; i < m_numConn; i++) {
            resetPoolSessionStats(i);
        }
        m_foundBlocks = 0;
    }

    virtual uint64_t getBestSessionDiff() {
        return maxBestSession();
    }

    virtual int getPoolErrors() {
        int n = 0;
        for (int i = 0; i < m_numConn; i++) n += m_stratumTasks[i] ? m_stratumTasks[i]->m_poolErrors : 0;
        return n;
    }

    virtual int getCompatPingPoolIndex() {
        return (m_balance >= 50) ? 0 : 1;
    }
};
