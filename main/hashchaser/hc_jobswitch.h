// hcukOS v2.1.0-rc7: fast job-switch burst coordinator, stale-job epoch guard, and per-slot latency/stale metrics
// Pure C++17 header (no ESP-IDF dependency) so it can be unit-tested on host.
#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>

namespace hc {

class JobSwitchTracker {
  public:
    static constexpr int MAX_CONN = 6;
    static constexpr int64_t STALE_WAIT_TIMEOUT_US = 2000000LL; // 2 s safety cap

    struct SlotMetrics {
        uint32_t switchCount;
        float lastMs;
        float avgMs;
        float maxMs;
        uint32_t stale;
        uint32_t staleSuppressed;
    };

    JobSwitchTracker() { resetAll(); }

    void resetAll() {
        m_urgentMask = 0;
        m_burstCursor = 0;
        for (int i = 0; i < MAX_CONN; i++) {
            m_gen[i].store(1, std::memory_order_relaxed);
            m_staleShares[i].store(0, std::memory_order_relaxed);
            m_staleSuppressed[i].store(0, std::memory_order_relaxed);
            memset(m_prevHash[i], 0, 32);
            m_hasPrevHash[i] = false;
            m_staleWait[i] = false;
            m_staleSinceUs[i] = 0;
            m_pendingNotifyUs[i] = 0;
            m_switchCount[i] = 0;
            m_lastSwitchUs[i] = 0;
            m_maxSwitchUs[i] = 0;
            m_sumSwitchUs[i] = 0;
        }
    }

    // Reset session metrics (latency + stale counters) for one connection without rewinding gen
    void resetStats(int pool) {
        if (pool < 0 || pool >= MAX_CONN) return;
        m_staleShares[pool].store(0, std::memory_order_relaxed);
        m_staleSuppressed[pool].store(0, std::memory_order_relaxed);
        m_switchCount[pool] = 0;
        m_lastSwitchUs[pool] = 0;
        m_maxSwitchUs[pool] = 0;
        m_sumSwitchUs[pool] = 0;
    }

    // Called under current_stratum_job_mutex when mining.notify arrives.
    // Returns the new generation for pool. Sets bits in *siblingStaleMaskOut for any sibling
    // connection that was still mining the exact same superseded prev_block_hash.
    uint32_t onNotify(int pool, const uint8_t *prevHash32, bool cleanJobs, int64_t nowUs,
                      uint32_t *siblingStaleMaskOut = nullptr) {
        if (siblingStaleMaskOut) *siblingStaleMaskOut = 0;
        if (pool < 0 || pool >= MAX_CONN) return 0;

        m_staleWait[pool] = false;
        m_staleSinceUs[pool] = 0;

        uint8_t oldHash[32];
        bool hadOld = m_hasPrevHash[pool];
        if (hadOld) memcpy(oldHash, m_prevHash[pool], 32);

        bool hasNew = (prevHash32 != nullptr && !isAllZero32(prevHash32));
        if (hasNew) {
            memcpy(m_prevHash[pool], prevHash32, 32);
            m_hasPrevHash[pool] = true;
        }

        if (cleanJobs) {
            uint32_t nextGen = m_gen[pool].load(std::memory_order_relaxed) + 1;
            if (nextGen == 0) nextGen = 1;
            m_gen[pool].store(nextGen, std::memory_order_release);
            m_urgentMask |= (1u << pool);
            m_pendingNotifyUs[pool] = nowUs;

            // Same-pool burst invalidation: if prev_block_hash actually changed, any sibling
            // still holding the superseded oldHash is guaranteed to be mining the old block.
            if (hadOld && hasNew && memcmp(oldHash, prevHash32, 32) != 0) {
                uint32_t sibMask = 0;
                for (int q = 0; q < MAX_CONN; q++) {
                    if (q == pool) continue;
                    if (m_hasPrevHash[q] && !m_staleWait[q] && memcmp(m_prevHash[q], oldHash, 32) == 0) {
                        uint32_t qGen = m_gen[q].load(std::memory_order_relaxed) + 1;
                        if (qGen == 0) qGen = 1;
                        m_gen[q].store(qGen, std::memory_order_release);
                        m_staleWait[q] = true;
                        m_staleSinceUs[q] = nowUs;
                        m_urgentMask &= ~(1u << q);
                        m_pendingNotifyUs[q] = 0;
                        sibMask |= (1u << q);
                    }
                }
                if (siblingStaleMaskOut) *siblingStaleMaskOut = sibMask;
            }
            return nextGen;
        }
        return m_gen[pool].load(std::memory_order_relaxed);
    }

    // Called under current_stratum_job_mutex on disconnect/invalidation
    void onInvalidate(int pool) {
        if (pool < 0 || pool >= MAX_CONN) return;
        uint32_t nextGen = m_gen[pool].load(std::memory_order_relaxed) + 1;
        if (nextGen == 0) nextGen = 1;
        m_gen[pool].store(nextGen, std::memory_order_release);
        m_hasPrevHash[pool] = false;
        memset(m_prevHash[pool], 0, 32);
        m_staleWait[pool] = false;
        m_staleSinceUs[pool] = 0;
        m_urgentMask &= ~(1u << pool);
        m_pendingNotifyUs[pool] = 0;
    }

    // Pop next urgent slot using rotating cursor for fairness across multi-pool bursts.
    // Returns -1 if no urgent slot is pending.
    int popUrgent() {
        if (m_urgentMask == 0) return -1;
        for (int off = 0; off < MAX_CONN; off++) {
            int ch = (m_burstCursor + off) % MAX_CONN;
            if (m_urgentMask & (1u << ch)) {
                m_urgentMask &= ~(1u << ch);
                m_burstCursor = (uint8_t) ((ch + 1) % MAX_CONN);
                return ch;
            }
        }
        return -1;
    }

    bool hasUrgent() const { return m_urgentMask != 0; }

    // True if pool is known to hold a superseded block hash and is waiting for its own notify.
    bool isStaleWaiting(int pool, int64_t nowUs) {
        if (pool < 0 || pool >= MAX_CONN || !m_staleWait[pool]) return false;
        if (nowUs - m_staleSinceUs[pool] > STALE_WAIT_TIMEOUT_US) {
            m_staleWait[pool] = false;
            return false;
        }
        return true;
    }

    // Called under current_stratum_job_mutex right after asics->sendWork() completes.
    // Returns false if builtGen was superseded while sendWork() was in flight (caller must discard job).
    bool onAsicPush(int pool, uint32_t builtGen, int64_t nowUs) {
        if (pool < 0 || pool >= MAX_CONN) return false;
        if (m_gen[pool].load(std::memory_order_acquire) != builtGen) {
            return false;
        }
        int64_t t0 = m_pendingNotifyUs[pool];
        if (t0 > 0 && nowUs >= t0) {
            uint32_t dt = (uint32_t) std::min<int64_t>(nowUs - t0, 60000000LL);
            m_lastSwitchUs[pool] = dt;
            if (dt > m_maxSwitchUs[pool]) m_maxSwitchUs[pool] = dt;
            m_sumSwitchUs[pool] += dt;
            m_switchCount[pool]++;
            m_pendingNotifyUs[pool] = 0;
        }
        return true;
    }

    uint32_t gen(int pool) const {
        if (pool < 0 || pool >= MAX_CONN) return 0;
        return m_gen[pool].load(std::memory_order_acquire);
    }

    // Lock-free check safe to call from asic_result_task before submitting a share.
    bool isGenCurrent(int pool, uint32_t jobGen) const {
        if (pool < 0 || pool >= MAX_CONN) return true;
        if (jobGen == 0) return true;
        return m_gen[pool].load(std::memory_order_acquire) == jobGen;
    }

    void onStaleRejected(int pool) {
        if (pool < 0 || pool >= MAX_CONN) return;
        m_staleShares[pool].fetch_add(1, std::memory_order_relaxed);
    }

    void onStaleSuppressed(int pool) {
        if (pool < 0 || pool >= MAX_CONN) return;
        m_staleSuppressed[pool].fetch_add(1, std::memory_order_relaxed);
    }

    SlotMetrics metrics(int pool) const {
        SlotMetrics m{0, 0.0f, 0.0f, 0.0f, 0, 0};
        if (pool < 0 || pool >= MAX_CONN) return m;
        uint32_t cnt = m_switchCount[pool];
        m.switchCount = cnt;
        m.lastMs = m_lastSwitchUs[pool] / 1000.0f;
        m.maxMs = m_maxSwitchUs[pool] / 1000.0f;
        m.avgMs = cnt ? ((float) ((double) m_sumSwitchUs[pool] / (double) cnt) / 1000.0f) : 0.0f;
        m.stale = m_staleShares[pool].load(std::memory_order_relaxed);
        m.staleSuppressed = m_staleSuppressed[pool].load(std::memory_order_relaxed);
        return m;
    }

    static double stalePct(uint64_t accepted, uint64_t rejected, uint32_t stale) {
        uint64_t total = accepted + rejected;
        if (total == 0) return 0.0;
        return (100.0 * (double) stale) / (double) total;
    }

    // Detect stale-share rejection reasons in SV1 ([21, "stale-previous-block", null], etc.) and SV2 ("stale-share")
    static bool isStaleReason(int errCode, const char *errMsg) {
        if (errCode == 21) return true;
        if (!errMsg || !errMsg[0]) return false;
        return containsCI(errMsg, "stale") || containsCI(errMsg, "job not found") || containsCI(errMsg, "prev");
    }

  private:
    static bool isAllZero32(const uint8_t *p) {
        for (int i = 0; i < 32; i++) if (p[i] != 0) return false;
        return true;
    }

    static bool containsCI(const char *hay, const char *needle) {
        size_t nlen = strlen(needle);
        if (nlen == 0) return true;
        for (const char *p = hay; *p; p++) {
            size_t i = 0;
            while (i < nlen && p[i] && std::tolower((unsigned char) p[i]) == std::tolower((unsigned char) needle[i])) {
                i++;
            }
            if (i == nlen) return true;
        }
        return false;
    }

    std::atomic<uint32_t> m_gen[MAX_CONN];
    std::atomic<uint32_t> m_staleShares[MAX_CONN];
    std::atomic<uint32_t> m_staleSuppressed[MAX_CONN];
    uint8_t m_prevHash[MAX_CONN][32];
    bool m_hasPrevHash[MAX_CONN];
    bool m_staleWait[MAX_CONN];
    int64_t m_staleSinceUs[MAX_CONN];
    int64_t m_pendingNotifyUs[MAX_CONN];
    uint32_t m_urgentMask;
    uint8_t m_burstCursor;
    uint32_t m_switchCount[MAX_CONN];
    uint32_t m_lastSwitchUs[MAX_CONN];
    uint32_t m_maxSwitchUs[MAX_CONN];
    uint64_t m_sumSwitchUs[MAX_CONN];
};

inline JobSwitchTracker &jobSwitch() {
    static JobSwitchTracker s_tracker;
    return s_tracker;
}

} // namespace hc
