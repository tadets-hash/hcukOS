#include <limits.h>
#include <pthread.h>
#include <string.h>
#include <sys/time.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "mining.h"

#include "global_state.h"
#include "create_jobs_task.h"
#include "can_sender.h"
#include "can_master_task.h"

#include "boards/board.h"
#include "macros.h"
#include "system.h"
#include "hashchaser/hc_jobswitch.h"

#define PRIMARY 0
#define SECONDARY 1

static const char *TAG = "create_jobs_task";

pthread_mutex_t job_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t job_cond = PTHREAD_COND_INITIALIZER;
static bool s_jobWakePending = false;

pthread_mutex_t current_stratum_job_mutex = PTHREAD_MUTEX_INITIALIZER;

// ============================================================================
// MiningInfoBase - abstract interface for protocol-agnostic job construction
// ============================================================================

MiningInfoBase::~MiningInfoBase() {}

// ============================================================================
// MiningInfoV1 - Stratum V1 job construction
// ============================================================================

class MiningInfoV1 : public MiningInfoBase {
  public:
    mining_notify *current_job = nullptr;

    char *extranonce_str = nullptr;
    int extranonce_2_len = 0;

    char *next_extranonce_str = nullptr;
    int next_extranonce_2_len = 0;

    uint32_t stratum_difficulty = 8192;
    uint32_t active_stratum_difficulty = 8192;
    uint32_t version_mask = 0;

  public:
    MiningInfoV1()
    {
        current_job = (mining_notify *) CALLOC(1, sizeof(mining_notify));
    }

    ~MiningInfoV1() override
    {
        safe_free(extranonce_str);
        safe_free(next_extranonce_str);
        if (current_job) {
            safe_free(current_job->job_id);
            safe_free(current_job->coinbase_1);
            safe_free(current_job->coinbase_2);
            free(current_job);
        }
    }

    // --- MiningInfoBase interface ---

    bm_job* buildBmJob(uint32_t extranonce_2, int pool_id, uint32_t asic_diff) override
    {
        // the parser only accepts 1..MAX_EXTRANONCE_2_LEN, never size a stack buffer from the pool
        if (extranonce_2_len < 1 || extranonce_2_len > MAX_EXTRANONCE_2_LEN) {
            ESP_LOGE(TAG, "invalid extranonce2 size %d", extranonce_2_len);
            return nullptr;
        }

        // generate extranonce2 hex string
        char extranonce_2_str[MAX_EXTRANONCE_2_LEN * 2 + 1]; // +1 zero termination
        snprintf(extranonce_2_str, extranonce_2_len * 2 + 1, "%0*lx", (int) extranonce_2_len * 2, (unsigned long) extranonce_2);

        // generate coinbase tx
        int coinbase_tx_len = strlen(current_job->coinbase_1) + strlen(extranonce_str) + strlen(extranonce_2_str) +
                              strlen(current_job->coinbase_2);
        char *coinbase_tx = (char *) MALLOC(coinbase_tx_len + 1);
        if (!coinbase_tx) {
            ESP_LOGE(TAG, "no memory for coinbase tx");
            return nullptr;
        }
        snprintf(coinbase_tx, coinbase_tx_len + 1, "%s%s%s%s", current_job->coinbase_1, extranonce_str,
                 extranonce_2_str, current_job->coinbase_2);

        // calculate merkle root
        char merkle_root[65];
        calculate_merkle_root_hash(coinbase_tx, current_job->_merkle_branches, current_job->n_merkle_branches,
                                   merkle_root);
        free(coinbase_tx);

        // we need malloc because we will save it in the job array
        bm_job *next_job = (bm_job *) MALLOC(sizeof(bm_job));
        if (!next_job) {
            ESP_LOGE(TAG, "no memory for job");
            return nullptr;
        }
        construct_bm_job(current_job, merkle_root, version_mask, next_job);
        next_job->jobid = strdup(current_job->job_id);
        next_job->extranonce2 = strdup(extranonce_2_str);
        next_job->pool_diff = active_stratum_difficulty;
        next_job->pool_id = pool_id;
        next_job->job_gen = 0;
        next_job->asic_diff = asic_diff;

        return next_job;
    }

    bool isValid() const override
    {
        // a job needs both the notify and the extranonce1 from the subscribe result.
        // After invalidate() a mining.notify can arrive without a usable subscribe
        // result (e.g. malformed response), which would crash buildBmJob().
        return current_job->ntime != 0 && extranonce_str && current_job->job_id && current_job->coinbase_1 &&
               current_job->coinbase_2;
    }

    bool isNewWork(uint32_t &last_ntime) const override
    {
        if (last_ntime != current_job->ntime) {
            last_ntime = current_job->ntime;
            return true;
        }
        return false;
    }

    const char* getJobId() const override
    {
        return current_job->job_id;
    }

    uint32_t getActiveDifficulty() const override
    {
        return active_stratum_difficulty;
    }

    uint32_t getVersionMask() const override
    {
        return version_mask;
    }

    void invalidate() override
    {
        // mark as invalid
        current_job->ntime = 0;
        safe_free(extranonce_str);
        safe_free(next_extranonce_str);
        safe_free(current_job->job_id);
        safe_free(current_job->coinbase_1);
        safe_free(current_job->coinbase_2);
    }

    // --- V1-specific methods ---

    void set_version_mask(uint32_t mask)
    {
        version_mask = mask;
    }

    bool set_difficulty(uint32_t difficulty)
    {
        // new difficulty?
        bool is_new = stratum_difficulty != difficulty;

        // set difficulty
        stratum_difficulty = difficulty;
        return is_new;
    }

    void set_enonce(char *enonce, int enonce2_len)
    {
        safe_free(extranonce_str);

        extranonce_str = strdup(enonce);
        extranonce_2_len = enonce2_len;
    }

    void set_next_enonce(char *enonce, int enonce2_len)
    {
        safe_free(next_extranonce_str);

        next_extranonce_str = strdup(enonce);
        next_extranonce_2_len = enonce2_len;
    }

    void create_job_mining_notify(mining_notify *notify)
    {
        // do we have a pending extranonce switch?
        if (next_extranonce_str) {
            safe_free(extranonce_str);
            extranonce_str = strdup(next_extranonce_str);
            extranonce_2_len = next_extranonce_2_len;
            safe_free(next_extranonce_str);
            next_extranonce_2_len = 0;
        }

        safe_free(current_job->job_id);
        safe_free(current_job->coinbase_1);
        safe_free(current_job->coinbase_2);

        // copy trivial types
        memcpy(current_job, notify, sizeof(mining_notify));
        // duplicate dynamic strings with unknown length
        current_job->job_id = strdup(notify->job_id);
        current_job->coinbase_1 = strdup(notify->coinbase_1);
        current_job->coinbase_2 = strdup(notify->coinbase_2);

        // set active difficulty with the mining.notify command
        active_stratum_difficulty = stratum_difficulty;
    }
};

// Global mining info instances - one per pool slot
static MiningInfoV1 s_miningInfoV1[STRATUM_MAX_CONN] = {};
MiningInfoBase* miningInfo[STRATUM_MAX_CONN] = {&s_miningInfoV1[0], &s_miningInfoV1[1], &s_miningInfoV1[2],
                                               &s_miningInfoV1[3], &s_miningInfoV1[4], &s_miningInfoV1[5]};

#define min(a, b) ((a < b) ? (a) : (b))
#define max(a, b) ((a > b) ? (a) : (b))

static void create_job_timer(TimerHandle_t xTimer)
{
    pthread_mutex_lock(&job_mutex);
    // rc8: the periodic tick must latch the wake as well. rc7 added s_jobWakePending so a notify
    // that arrived while sendWork() was busy is not lost, but the wait loop only proceeds when the
    // flag is set. The timer never set it, so periodic jobs stopped and the ASIC kept re-hashing
    // the same work (duplicate-share flood on rc7).
    s_jobWakePending = true;
    pthread_cond_signal(&job_cond);
    pthread_mutex_unlock(&job_mutex);
}

void trigger_job_creation()
{
    pthread_mutex_lock(&job_mutex);
    s_jobWakePending = true;
    pthread_cond_signal(&job_cond);
    pthread_mutex_unlock(&job_mutex);
}

// Ensure miningInfo[pool] points to the V1 instance.
// Called by all V1 free functions to handle mixed-protocol fallback
// (e.g., pool was SV2 and switched to V1 - miningInfo might still
// point to a V2 instance from create_jobs_sv2.cpp).
static MiningInfoV1* ensureV1(int pool)
{
    if (miningInfo[pool] != &s_miningInfoV1[pool]) {
        // Reset to V1 instance (V2 instances are owned by create_jobs_sv2.cpp)
        s_miningInfoV1[pool].invalidate();
        miningInfo[pool] = &s_miningInfoV1[pool];
    }
    return &s_miningInfoV1[pool];
}

void create_job_set_version_mask(int pool, uint32_t mask)
{
    PThreadGuard g(current_stratum_job_mutex);
    ensureV1(pool)->set_version_mask(mask);
}

bool create_job_set_difficulty(int pool, uint32_t difficulty)
{
    PThreadGuard g(current_stratum_job_mutex);
    return ensureV1(pool)->set_difficulty(difficulty);
}

void create_job_set_enonce(int pool, char *enonce, int enonce2_len)
{
    PThreadGuard g(current_stratum_job_mutex);
    ensureV1(pool)->set_enonce(enonce, enonce2_len);
}

void set_next_enonce(int pool, char *enonce, int enonce2_len)
{
    PThreadGuard g(current_stratum_job_mutex);
    ensureV1(pool)->set_next_enonce(enonce, enonce2_len);
}

void create_job_mining_notify(int pool, mining_notify *notify, bool abandonWork)
{
    {
        PThreadGuard g(current_stratum_job_mutex);
        uint32_t sibMask = 0;
        hc::jobSwitch().onNotify(pool, notify ? notify->_prev_block_hash : nullptr, abandonWork,
                                 esp_timer_get_time(), &sibMask);
        // clear jobs for pool and any sibling slot known to hold the superseded prev_block_hash
        if (abandonWork) {
            asicJobs.cleanJobs(pool);
        }
        for (int q = 0; q < STRATUM_MAX_CONN; q++) {
            if (sibMask & (1u << q)) {
                asicJobs.cleanJobs(q);
            }
        }
        ensureV1(pool)->create_job_mining_notify(notify);
    }
    trigger_job_creation();
}

void create_job_invalidate(int pool)
{
    PThreadGuard g(current_stratum_job_mutex);
    hc::jobSwitch().onInvalidate(pool);
    miningInfo[pool]->invalidate();
    asicJobs.cleanJobs(pool);
}

void create_jobs_task(void *pvParameters)
{
    Board *board = SYSTEM_MODULE.getBoard();
    Asic *asics = board->getAsics();

    ESP_LOGI(TAG, "ASIC Job Interval: %d ms", board->getAsicJobIntervalMs());
    SYSTEM_MODULE.notifyMiningStarted();
    ESP_LOGI(TAG, "ASIC Ready!");

    // Create the timer
    TimerHandle_t job_timer = xTimerCreate(TAG, pdMS_TO_TICKS(board->getAsicJobIntervalMs()), pdTRUE, NULL, create_job_timer);

    if (job_timer == NULL) {
        ESP_LOGE(TAG, "Failed to create timer");
        return;
    }

    // Start the timer
    if (xTimerStart(job_timer, 0) != pdPASS) {
        ESP_LOGE(TAG, "Failed to start timer");
        return;
    }

    uint32_t last_ntime[STRATUM_MAX_CONN]{0};
    uint64_t last_submit_time = 0;
    uint32_t extranonce_2 = 0;

    // CAN: per-slave rolling counters (upper 7 bits = slave_id, lower 25 = counter)
    uint32_t slave_counters[CAN_SLAVE_MAX] = {0};

    int lastJobInterval = board->getAsicJobIntervalMs();

    while (1) {
        if (POWER_MANAGEMENT_MODULE.isShutdown()) {
            ESP_LOGW(TAG, "suspended");
            vTaskSuspend(NULL);
        }
        pthread_mutex_lock(&job_mutex);
        while (!s_jobWakePending) {
            pthread_cond_wait(&job_cond, &job_mutex); // Wait for the timer or external trigger
        }
        s_jobWakePending = false;
        pthread_mutex_unlock(&job_mutex);

        // job interval changed via UI
        if (board->getAsicJobIntervalMs() != lastJobInterval) {
            xTimerChangePeriod(job_timer, pdMS_TO_TICKS(board->getAsicJobIntervalMs()), 0);
            lastJobInterval = board->getAsicJobIntervalMs();
            continue;
        }

        bm_job *next_job = nullptr;
        int active_pool = 0;
        const char *active_pool_str = "";

        if (!STRATUM_MANAGER) {
            continue;
        }

        // hcukOS v2.1.0-rc7: priority burst path for clean_jobs=true slots.
        // Pop an urgent slot directly under current_stratum_job_mutex (no m_mutex contention).
        bool isUrgent = false;
        {
            PThreadGuard g(current_stratum_job_mutex);
            int up = hc::jobSwitch().popUrgent();
            if (up >= 0) {
                active_pool = up;
                isUrgent = true;
            }
        }

        if (!isUrgent) {
            // Normal scheduled tick: pick pool via weighted fair picker
            active_pool = STRATUM_MANAGER->getNextActivePool();
            if (active_pool < 0 || active_pool >= STRATUM_MAX_CONN) {
                active_pool = 0;
            }
        }

        uint32_t builtGen = 0;
        { // scope for mutex
            PThreadGuard g(current_stratum_job_mutex);
            int64_t nowUs = esp_timer_get_time();

            // Never push a known-stale sibling job while waiting for its clean_jobs notify
            if (!isUrgent && hc::jobSwitch().isStaleWaiting(active_pool, nowUs)) {
                int alt = -1;
                for (int off = 1; off < STRATUM_MAX_CONN; off++) {
                    int cand = (active_pool + off) % STRATUM_MAX_CONN;
                    if (!hc::jobSwitch().isStaleWaiting(cand, nowUs) && miningInfo[cand]->isValid()) {
                        alt = cand;
                        break;
                    }
                }
                if (alt < 0) {
                    continue;
                }
                active_pool = alt;
            }

            static const char *poolStr[STRATUM_MAX_CONN] = {"Pri", "Sec", "P3", "P4", "P5", "P6"};
            active_pool_str = poolStr[active_pool];

            // set current pool data
            MiningInfoBase *mi = miningInfo[active_pool];

            if (!mi->isValid() || !asics) {
                continue;
            }

            if (mi->isNewWork(last_ntime[active_pool])) {
                ESP_LOGI(TAG, "(%s) New Work Received %s", active_pool_str, mi->getJobId());
            }

            builtGen = hc::jobSwitch().gen(active_pool);
            uint32_t asic_diff = STRATUM_MANAGER->selectAsicDiff(active_pool, mi->getActiveDifficulty());
            next_job = mi->buildBmJob(extranonce_2, active_pool, asic_diff);
            if (next_job) {
                next_job->job_gen = builtGen;
            }
        } // mutex

        // out of memory or invalid pool parameters, try again on the next tick
        if (!next_job) {
            continue;
        }

        // set asic difficulty
        asics->setJobDifficultyMask(next_job->asic_diff);

        uint64_t current_time = esp_timer_get_time();
        if (last_submit_time) {
            ESP_LOGD(TAG, "(%s) job interval %dms", active_pool_str, (int) ((current_time - last_submit_time) / 1e3));
        }
        last_submit_time = current_time;

        int asic_job_id = asics->sendWork(extranonce_2, next_job);

        ESP_LOGD(TAG, "(%s) Sent Job (%d): %02X", active_pool_str, active_pool, asic_job_id);

        // Verify generation did not advance while sendWork() was in flight (prevents stale-job leak)
        bool stillCurrent = false;
        bool moreUrgent = false;
        {
            PThreadGuard g(current_stratum_job_mutex);
            stillCurrent = hc::jobSwitch().onAsicPush(active_pool, builtGen, esp_timer_get_time());
            if (stillCurrent) {
                asicJobs.storeJob(next_job, asic_job_id);
            }
            moreUrgent = hc::jobSwitch().hasUrgent();
        }

        if (!stillCurrent) {
            free_bm_job(next_job);
            // rc8: the work was already sent to the ASIC, so this extranonce2 is used up.
            extranonce_2++;
            trigger_job_creation();
            continue;
        }

        extranonce_2++;

        if (isUrgent) {
            xTimerReset(job_timer, 0);
        }
        if (moreUrgent) {
            trigger_job_creation();
        }

        // --- CAN: send raw job to each slave ---
        for (uint8_t slave = 0; slave < CAN_SLAVE_MAX; slave++) {
            if (!can_master_is_slave_active(slave)) continue;
            uint32_t e2 = can_make_extranonce2(slave, slave_counters[slave]++);

            bm_job *slave_job = nullptr;
            {
                PThreadGuard g(current_stratum_job_mutex);
                MiningInfoBase *mi = miningInfo[active_pool];
                if (mi->isValid()) {
                    uint32_t asic_diff = STRATUM_MANAGER->selectAsicDiff(active_pool, mi->getActiveDifficulty());
                    slave_job = mi->buildBmJob(e2, active_pool, asic_diff);
                }
            }

            if (slave_job) {
                can_send_raw_job(slave, (uint8_t) asic_job_id, slave_job);
                slaveAsicJobs[slave].storeJob(slave_job, asic_job_id);
                // slaveAsicJobs owns slave_job now — do not free here
            }
        }

    }

}
