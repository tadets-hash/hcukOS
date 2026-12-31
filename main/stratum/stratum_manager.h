#pragma once
#include <pthread.h>

#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include "lwip/inet.h"
#include "esp_log.h"
#include "ArduinoJson.h"

#include "coinbase_decoder.h"
#include "stratum_task.h"
#include "../tasks/ping_task.h"

#define DIFF_STRING_SIZE 12

#include "stratum_limits.h"
#include "hashchaser/hc_jobswitch.h"

/**
 * @brief StratumManager handles pool selection, connection management, and failover.
 */
class StratumTaskV2;

class StratumManager {
    friend StratumTaskBase;
    friend StratumTaskV1;
    friend StratumTaskV2;
    friend PingTask;
  public:
    enum Selected
    {
        PRIMARY = 0,
        SECONDARY = 1
    };

    enum PoolMode
    {
        FAILOVER = 0,
        DUAL = 1
    };

  protected:

    const char *m_tag = "stratum-manager"; ///< Debug tag for logging

    pthread_mutex_t m_mutex = PTHREAD_MUTEX_INITIALIZER; ///< Mutex for thread safety
    StratumApiV1Message m_stratum_api_v1_message;        ///< API message handler
    PoolMode m_poolmode;                                 // default FAILOVER
    uint64_t m_lastSubmitResponseTimestamp = 0;              ///< Timestamp of last submitted share response
    int64_t m_lastSubmitUs[STRATUM_MAX_CONN]{};              ///< hcukOS v2.1: per-pool submit timestamp
    float m_lastShareMs[STRATUM_MAX_CONN]{};                 ///< hcukOS v2.1: per-pool share response RTT (ms)

    StratumTaskBase *m_stratumTasks[STRATUM_MAX_CONN]{};                    ///< Primary and secondary Stratum tasks
    PingTask *m_pingTasks[STRATUM_MAX_CONN]{};
    StratumConfig *m_stratumConfig[STRATUM_MAX_CONN]{};

    uint32_t m_totalFoundBlocks = 0;
    uint32_t m_foundBlocks = 0;

    // Difficulty tracking (compatibility)
    uint64_t m_totalBestDiff = 0;                       // Best nonce difficulty found
    char m_totalBestDiffString[DIFF_STRING_SIZE]{};        // String representation of the best difficulty
    char m_bestSessionDiffString[DIFF_STRING_SIZE]{}; // String representation of the best session difficulty

    bool m_initialized = false;

    // Coinbase decoder: extranonce state per pool + decoded result + verification
    char *m_extranonce1[STRATUM_MAX_CONN]{};
    int m_extranonce2_len[STRATUM_MAX_CONN]{};
    coinbase_result_t m_coinbaseResult[STRATUM_MAX_CONN]{};
    bool m_verificationOk[STRATUM_MAX_CONN]{};
    uint32_t m_verificationFailCount[STRATUM_MAX_CONN]{};
    uint32_t m_verificationCheckCount[STRATUM_MAX_CONN]{};
    // "" = not blocked, "address_not_found", "fee_exceeded"
    const char *m_verifyBlockedReason[STRATUM_MAX_CONN]{};

    // number of stratum connections this manager runs (stock: 2, hcukOS: 6)
    int m_numConn = 2;
    static int cidx(int pool) { return (pool >= 0 && pool < STRATUM_MAX_CONN) ? pool : 0; }

    void processCoinbase(int pool, const mining_notify *notify);
    void processCoinbase(int pool, const char *coinbase_1_hex, const char *coinbase_2_hex,
                         uint32_t version, uint32_t nbits,
                         const char *extranonce1_hex, int extranonce2_len);
    void storeExtranonce(int pool, const char *extranonce, int extranonce2_len);
    void runVerification(int pool);
    // v2: coinbase-verify settings of the endpoint a connection uses (stock: pools 1/2 only)
    virtual void verifyCfg(int pool, uint16_t *mode, uint16_t *maxFee, bool *force);

    PoolMode getPoolMode() const
    {
        return m_poolmode;
    }

    void copyConfigInto(int pool, StratumConfig *dst);

    // Helper methods for connection management
    void connect(int index);     ///< Connect to a specified pool (0 = primary, 1 = secondary)
    void disconnect(int index);  ///< Disconnect from a specified pool
    bool isConnected(int index); ///< Check if a pool is connected

    // Handles incoming Stratum responses
    void dispatch(int pool, JsonDocument &doc);

    // Factory method for creating protocol-specific tasks
    virtual StratumTaskBase* createTask(int index);

    // HashChaser: reload the config of one connection (default: stock NVS keys)
    virtual bool reloadConfig(int index);

    // Core Stratum management task
    void task();

    // Clears queued mining jobs
    void cleanQueue();

    void freeStratumV1Message(StratumApiV1Message *message);

    // abstract methods
    // reconnect logic for failover mode
    virtual void reconnectTimerCallback(int index) = 0;
    virtual void connectedCallback(int index) = 0;
    virtual void disconnectedCallback(int index) = 0;
    virtual bool acceptsNotifyFrom(int pool) = 0;

    virtual void acceptedShare(int pool) = 0;
    virtual void rejectedShare(int pool) = 0;
    virtual void setPoolDifficulty(int pool, uint32_t diff) = 0;
    virtual void setNetworkDifficulty(int pool, uint32_t nbits) {}

    virtual int getPoolMode() = 0;

    // reset stats for a single pool (called from loadSettings with mutex held)
    virtual void resetPoolSessionStats(int pool) {
        hc::jobSwitch().resetStats(pool);
    }

  public:
    virtual void resetSessionStats() {
        PThreadGuard lock(m_mutex);
        m_foundBlocks = 0;
    }

    // v2.0.0-alpha.3: session best share only (Top Shares reset); found blocks / counters / errors untouched
    virtual void resetSessionBest() {}

    // Reset the persisted all-time stats (best difficulty, found blocks)
    void resetAllTimeStats();
    StratumManager(PoolMode mode);
    static void taskWrapper(void *pvParameters); ///< Wrapper function for task execution

    // Submit shares to the active Stratum pool
    // version_rolled = full rolled version (base | rolled bits)
    // version_base   = original block template version
    void recordShareResponse(int pool);
    float getLastShareMs(int pool) const { int i = cidx(pool); return m_lastShareMs[i]; }
    void submitShare(int pool, const char *jobid, const char *extranonce_2, const uint32_t ntime, const uint32_t nonce,
                     const uint32_t version_rolled, const uint32_t version_base);

    void checkForFoundBlock(int pool, double diff, uint32_t nbits);

    bool isAnyConnected();
    int getNumConnectedPools();

    void reconnectAll();
    void disconnectAll() { for (int i = 0; i < STRATUM_MAX_CONN; i++) disconnect(i); }

    virtual bool isDualPool() const { return false; }

    // hcukOS: lock-free type check (the guard task must never block on m_mutex)
    virtual bool isHcManager() const { return false; }
    void copyUser(int pool, char *buf, size_t len); // hcukOS beta4: stratum user of a connection ("" = none)
    void copyHost(int pool, char *buf, size_t len); // hcukOS v2: stratum host of a connection ("" = none)
    // hcukOS: non-blocking deadlock probe for the boot/lock guard (true = mutex was free)
    bool lockProbe()
    {
        if (pthread_mutex_trylock(&m_mutex) != 0) return false;
        pthread_mutex_unlock(&m_mutex);
        return true;
    }
    virtual bool isFallback() const { return false; }

    // verbose=false emits the slim legacy shape used by the v1 /api/system/info
    // (external clients like the Blocktrainer terminal depend on it); verbose=true
    // adds the dashboard-only per-pool fields (active/activeProtocol/encrypted/
    // verifyBlocked) for the v2 dashboard.
    virtual void getManagerInfoJson(JsonObject &obj, bool verbose);

    virtual void loadSettings() = 0;
    virtual void loadSettings(bool reconnect);
    virtual void saveSettings(const JsonDocument &doc);

    virtual bool isUsingFallback() {
        return false;
    }

    // abstract
    virtual const char *getResolvedIpForPool(int pool) const;

    virtual int getNextActivePool() = 0;

    virtual uint32_t selectAsicDiff(int pool, uint32_t poolDiff) = 0;

    virtual void checkForBestDiff(int pool, double diff, uint32_t nbits) = 0;

    bool isInitialized() {
        return m_initialized;
    }

    // compatibility
    virtual uint64_t getSharesAccepted() = 0;
    virtual uint64_t getSharesRejected() = 0;

    uint32_t getTotalFoundBlocks() {
        return m_totalFoundBlocks;
    }

    uint32_t getFoundBlocks() {
        return m_foundBlocks;
    }

    const char* getBestDiffString() {
        return m_totalBestDiffString;
    }

    uint64_t getBestDiff() {
        return m_totalBestDiff;
    }

    virtual uint64_t getBestSessionDiff() = 0;

    const char *getBestSessionDiffString() {
        return m_bestSessionDiffString;
    }

    virtual int getPoolErrors() = 0;

    virtual uint32_t getPoolDifficulty() = 0;
    virtual double getNetworkDifficulty() { return 0; }

    coinbase_result_t getCoinbaseResult(int pool) {
        PThreadGuard lock(m_mutex);
        return m_coinbaseResult[cidx(pool)];
    }

    void setCoinbaseResult(int pool, const coinbase_result_t &result) {
        PThreadGuard lock(m_mutex);
        m_coinbaseResult[cidx(pool)] = result;
        runVerification(cidx(pool));
    }

    bool getVerificationOk(int pool) {
        PThreadGuard lock(m_mutex);
        return m_verificationOk[cidx(pool)];
    }

    uint32_t getVerificationFailCount(int pool) {
        PThreadGuard lock(m_mutex);
        return m_verificationFailCount[cidx(pool)];
    }

    uint32_t getVerificationCheckCount(int pool) {
        PThreadGuard lock(m_mutex);
        return m_verificationCheckCount[cidx(pool)];
    }

    void rerunVerification(int pool) {
        PThreadGuard lock(m_mutex);
        runVerification(cidx(pool));
    }

    void resetVerificationStats(int pool) {
        PThreadGuard lock(m_mutex);
        m_verificationCheckCount[cidx(pool)] = 0;
        m_verificationFailCount[cidx(pool)] = 0;
    }

    bool isVerifyBlocked(int pool) const { return m_verifyBlockedReason[cidx(pool)] != nullptr; }
    const char *getVerifyBlockedReason(int pool) const { return m_verifyBlockedReason[cidx(pool)]; }

    void clearVerifyBlocked(int pool) {
        m_verifyBlockedReason[cidx(pool)] = nullptr;
    }

    virtual int getCompatPingPoolIndex() = 0;

    int getNumConnections() const { return m_numConn; }

    PingTask *getPingTask(int i) {
        return m_pingTasks[cidx(i)];
    }
};

double get_last_ping_rtt();
double get_recent_ping_loss();
