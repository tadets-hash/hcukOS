// hcukOS (HashChaser) beta3 - schedules, per-pool failover supervision and best-share history
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_service.h"
#include "hc_bfswitch.h"
#include <new>

#include <pthread.h>
#include <string.h>
#include <time.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include <fcntl.h>
#include <errno.h>

#include "global_state.h"
#include "hc_config.h"
#include "hc_core.h"
#include "hc_guard.h"
#include "hc_beta5.h"
#include "hc_lcd.h"
#include "hc_splash.h"
#include "hc_logo.h"
#include "hc_coin.h"
#include "hc_v2.h"
#include "hc_v2fw.h"
#include "macros.h"
#include "nvs_config.h"
#include "stratum/stratum_manager_hc.h"

static const char *TAG = "hashchaser";

namespace hc {

static pthread_mutex_t s_mutex = PTHREAD_MUTEX_INITIALIZER;
static BestStore s_best;            // internal RAM (~2KB)
static WorkerTable s_workers;       // beta4: worker names (part after the last '.') of the records
static volatile uint16_t s_chanWorker[STRATUM_MAX_CONN] = {0}; // current worker index per connection
static volatile bool s_bestDirty = false;
static volatile bool s_bestForceFlush = false;
static volatile bool s_allTimeDirty = false;
static const int64_t ALLTIME_FLUSH_US = 5LL * 60LL * 1000000LL;
static int64_t s_lastFlushUs = 0;

static StratumManagerHC *s_mgr = nullptr;
static volatile int s_activeSlot[STRATUM_MAX_CONN] = {0, 1, 2, 3, 4, 5};

static HcState s_state;
static char s_activePerfName[24] = ""; // item 12a
static volatile bool s_reload = true;
static int s_activeSched = -2; // -2 = never evaluated
static char s_activeName[24] = "";

static const int64_t FLUSH_INTERVAL_US = 30LL * 60LL * 1000000LL;
static TaskHandle_t s_task = nullptr;
static volatile bool s_flushAllReq = false;   // v2: restart paths save the history first
static volatile uint32_t s_flushAllDone = 0;
static int findActiveSchedule(time_t now);

// ---------------------------------------------------------------- persistence
static void bestLoad()
{
    nvs_handle_t h;
    s_best.reset();
    s_workers.reset();
    if (nvs_open("hcbest", NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(BestStore);
        // beta3: heap, not the (3.5 KB) main task stack
        BestStore *tmp = new (std::nothrow) BestStore();
        size_t stored = 0;
        nvs_get_blob(h, "store", NULL, &stored);
        if (tmp && stored == sizeof(BestStore) && nvs_get_blob(h, "store", tmp, &len) == ESP_OK &&
            len == sizeof(BestStore) && tmp->valid()) {
            s_best = *tmp;
            ESP_LOGI(TAG, "best-share history loaded (all-time %.0f)", s_best.allTime.diff);
        } else if (stored == sizeof(BestStoreV1)) {
            // beta5: beta4 history (16-byte records) -> keep everything, uptime unknown ("—")
            BestStoreV1 *old = new (std::nothrow) BestStoreV1();
            len = sizeof(BestStoreV1);
            if (old && nvs_get_blob(h, "store", old, &len) == ESP_OK && len == sizeof(BestStoreV1) && old->valid()) {
                migrateBestV1(*old, s_best);
                s_bestDirty = true;
                s_bestForceFlush = true; // saved in the new format by the service task
                ESP_LOGI(TAG, "beta4 best-share history migrated (all-time %.0f)", s_best.allTime.diff);
            }
            delete old;
        }
        delete tmp;
        WorkerTable *wt = new (std::nothrow) WorkerTable();
        len = sizeof(WorkerTable);
        if (wt && nvs_get_blob(h, "workers", wt, &len) == ESP_OK && len == sizeof(WorkerTable) && wt->valid()) {
            s_workers = *wt;
        }
        delete wt;
        nvs_close(h);
    }
}

static void bestFlush()
{
    // beta4: static copies (BestStore ~2 KB + worker table ~0.5 KB, off the service task stack;
    // only the service task flushes)
    static BestStore copy;
    static WorkerTable wcopy;
    {
        PThreadGuard g(s_mutex);
        copy = s_best;
        wcopy = s_workers;
        s_bestDirty = false;
        s_bestForceFlush = false;
        s_allTimeDirty = false;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open("hcbest", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, "store", &copy, sizeof(copy));
        if (err == ESP_OK) err = nvs_set_blob(h, "workers", &wcopy, sizeof(wcopy));
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "best-share flush failed: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "best-share history saved");
    }
    s_lastFlushUs = esp_timer_get_time();
}

void serviceInit()
{
    beta5Init();
    v2Init(); // v2: long history (raw flash), miner name, auto reboot, LCD rotation
    bestLoad();
    // seed all-time from the stock persisted best difficulty (timestamp unknown)
    uint64_t stock = Config::getBestDiff();
    PThreadGuard g(s_mutex);
    if ((double) stock > s_best.allTime.diff) {
        s_best.allTime.diff = (double) stock;
        s_best.allTime.ts = 0;
        s_best.allTime.pool = 0;
        s_best.allTime.slot = 0xff;
    }
    v2Seed(s_best); // v2: first boot of v2 - copy the existing best shares into the long history
}

void serviceSetManager(StratumManagerHC *mgr)
{
    s_mgr = mgr;
}

void bestRecord(int pool, double diff, double netDiff)
{
    // cheap reject without the lock: below everything we track
    if (!(diff > 0)) return;
    time_t now = 0;
    time(&now);
    uint32_t ts = now >= 1700000000 ? (uint32_t) now : 0;
    int p = (pool >= 0 && pool < STRATUM_MAX_CONN) ? pool : 0;
    uint8_t slot = (uint8_t) (s_activeSlot[p] >= 0 ? s_activeSlot[p] : 0xff);
    uint32_t up = sessionUptimeS();
    uint16_t worker = s_chanWorker[p];
    {
    PThreadGuard g(s_mutex);
    double prevAll = s_best.allTime.diff;
    // beta5: alerts need the best of the last 24 h before this share (only looked up for shares
    // that can matter: above the lowest top-10 entry or the hourly bucket bests)
    double prev24 = 0;
    bool candidate = diff > prevAll || (netDiff > 0 && diff >= netDiff) || diff > s_best.top[BEST_TOP - 1].diff;
    if (!candidate && ts) {
        const ShareRec &hb = s_best.hourly[(ts / 3600) % BEST_HOURS];
        candidate = hb.ts / 3600 != ts / 3600 || diff > hb.diff;
    }
    if (candidate && ts) prev24 = s_best.bestWithin(ts, 86400).diff;
    if (s_best.record(diff, ts, (uint8_t) p, slot, worker, up, v2Tag(p))) {
        s_bestDirty = true;
        if (s_best.allTime.diff > prevAll) s_allTimeDirty = true;
    }
    if (candidate) {
        alertCheckNamed(p, slot == 0xff ? -1 : slot, s_workers.get(worker), diff, netDiff, prevAll, prev24, ts, up);
    }
    }
    // v2: daily best (rolling year), top 100 and the blocks-found log (own lock)
    v2Share(p, slot == 0xff ? -1 : slot, diff, netDiff, ts, worker, up);
}

void bestResetTop()
{
    v2ResetTop();
    {
        PThreadGuard g(s_mutex);
        s_best.resetTop();
        s_bestDirty = true;
        s_bestForceFlush = true;
    }
    if (s_mgr) s_mgr->resetSessionBest();
}

void bestReset(bool includeAllTime)
{
    // (the all-time path already runs inside StratumManager::resetAllTimeStats, which resets the session itself)
    if (!includeAllTime && s_mgr) s_mgr->resetSessionBest();
    v2Reset(includeAllTime);
    PThreadGuard g(s_mutex);
    s_best.resetKeepAllTime(!includeAllTime);
    if (includeAllTime) Config::setBestDiff(0); // else the stock best difficulty would re-seed it at the next boot
    // keep the names the connections currently use
    WorkerTable keep;
    keep.reset();
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        uint16_t w = s_chanWorker[ch];
        if (w) memcpy(keep.name[w - 1], s_workers.name[w - 1], WORKER_LEN);
    }
    s_workers = keep;
    s_bestDirty = true;
    s_bestForceFlush = true;
}

static void recToJson(const ShareRec &r, JsonObject o, const WorkerTable *wt)
{
    o["diff"] = r.diff;
    o["ts"] = r.ts;
    o["pool"] = r.diff > 0 ? r.pool + 1 : 0;
    o["slot"] = (r.diff > 0 && r.slot != 0xff) ? r.slot + 1 : 0;
    // beta4: worker name only (part after the last '.'), never the address; "" = unknown/default
    o["worker"] = (r.diff > 0 && wt) ? wt->get(r.worker) : "";
    o["workerKnown"] = r.diff > 0 && r.worker != 0;
    o["uptimeS"] = r.diff > 0 ? r.uptime : 0; // beta5: 0 = unknown (recorded before beta5)
    // v2: coin + pool host at the time of the share ("?" / "" for shares recorded before v2)
    o["coin"] = (r.diff > 0 && shareHasCoin(r)) ? coinTicker(shareCoin(r)) : "?";
    if (r.diff > 0 && shareHost(r)) {
        char hb[HOST_LEN];
        o["host"] = v2HostName(shareHost(r), hb, sizeof(hb));
    }
    if (r.diff > 0 && r.slot != 0xff && r.slot < NUM_POOLS) {
        char nm[48];
        slotName(r.slot, nm, sizeof(nm));
        o["poolName"] = nm;
    }
}

// beta4: service task, every ~30 s: worker part of the stratum user each connection uses now
static void refreshChannelWorkers()
{
    if (!STRATUM_MANAGER) return;
    static char user[160]; // service task only
    char w[WORKER_LEN];
    uint16_t idx[STRATUM_MAX_CONN];
    char names[STRATUM_MAX_CONN][WORKER_LEN];
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        user[0] = 0;
        STRATUM_MANAGER->copyUser(ch, user, sizeof(user));
        workerPart(user, names[ch], WORKER_LEN);
        // username without a worker part (no dot): record it as "default" - never the address
        if (user[0] && !names[ch][0]) snprintf(names[ch], WORKER_LEN, "default");
    }
    bool changed = false;
    PThreadGuard g(s_mutex);
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) idx[ch] = s_chanWorker[ch];
    for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) {
        snprintf(w, sizeof(w), "%s", names[ch]);
        idx[ch] = s_workers.intern(w, s_best, idx, STRATUM_MAX_CONN, &changed);
        s_chanWorker[ch] = idx[ch];
    }
    (void) changed; // saved with the next history flush (records referring to it mark it dirty)
}

void bestSnapshot(BestLcd &out)
{
    time_t now = 0;
    time(&now);
    out.timeValid = now >= 1700000000;
    static const uint32_t win[4] = {86400u, 7u * 86400u, 30u * 86400u, 365u * 86400u};
    PThreadGuard g(s_mutex); // no BestStore copy: the LCD task has a small stack
    for (int i = 0; i < 5; i++) {
        ShareRec r = i < 4 ? s_best.bestWithin((uint32_t) now, win[i]) : s_best.allTime;
        out.diff[i] = r.diff;
        out.ts[i] = r.ts;
        out.pool[i] = r.pool;
        out.slot[i] = r.slot;
    }
}

void bestToJson(JsonObject obj)
{
    time_t now = 0;
    time(&now);
    // beta5: heap copy (the store is 2.9 KB now, too big for an HTTP worker stack)
    BestStore *cp = (BestStore *) heap_caps_malloc(sizeof(BestStore), MALLOC_CAP_SPIRAM);
    if (!cp) return;
    BestStore &copy = *cp;
    WorkerTable *wt = new (std::nothrow) WorkerTable();
    {
        PThreadGuard g(s_mutex);
        copy = s_best;
        if (wt) *wt = s_workers;
    }
    obj["now"] = (uint32_t) now;
    obj["timeValid"] = now >= 1700000000;
    JsonObject w = obj["windows"].to<JsonObject>();
    recToJson(copy.bestWithin((uint32_t) now, 86400), w["day"].to<JsonObject>(), wt);
    recToJson(copy.bestWithin((uint32_t) now, 7 * 86400), w["week"].to<JsonObject>(), wt);
    recToJson(copy.bestWithin((uint32_t) now, 30 * 86400), w["month"].to<JsonObject>(), wt);
    recToJson(copy.bestWithin((uint32_t) now, 365 * 86400), w["year"].to<JsonObject>(), wt);
    recToJson(copy.allTime, w["allTime"].to<JsonObject>(), wt);
    JsonArray top = obj["top"].to<JsonArray>();
    for (int i = 0; i < BEST_TOP; i++) {
        if (copy.top[i].diff <= 0) break;
        recToJson(copy.top[i], top.add<JsonObject>(), wt);
    }
    // beta5: every distinct stored record, newest first (history export)
    {
        static ShareRec hist[BEST_HOURS + BEST_DAYS + BEST_WEEKS + BEST_TOP + 1];
        static pthread_mutex_t hm = PTHREAD_MUTEX_INITIALIZER;
        PThreadGuard hg(hm);
        int n = bestHistory(copy, hist, sizeof(hist) / sizeof(hist[0]));
        JsonArray ha = obj["history"].to<JsonArray>();
        for (int i = 0; i < n; i++) recToJson(hist[i], ha.add<JsonObject>(), wt);
    }
    JsonArray daily = obj["daily"].to<JsonArray>();
    for (int i = 0; i < BEST_DAYS; i++) {
        if (copy.daily[i].diff <= 0) continue;
        if (now - copy.daily[i].ts > 31 * 86400) continue;
        recToJson(copy.daily[i], daily.add<JsonObject>(), wt);
    }
    // v2: long windows (7 .. 365 days), top 100, 366 daily bests, blocks found
    v2BestToJson(obj["v2"].to<JsonObject>(), now >= 1700000000 ? (uint32_t) now : 0);
    if (wt) {
        JsonArray wn = obj["workers"].to<JsonArray>();
        for (int i = 1; i <= BEST_WORKERS; i++) wn.add(wt->get((uint16_t) i));
    }
    delete wt;
    free(cp);
}

// ---------------------------------------------------------------- schedules
const char *activeScheduleName()
{
    if (safeMode()) return "SAFE MODE"; // shown on the LCD
    return s_activeName;
}

int activeScheduleIndex()
{
    return s_activeSched < 0 ? -1 : s_activeSched;
}

void serviceReload()
{
    s_reload = true;
}

void statusToJson(JsonObject obj)
{
    time_t now = 0;
    time(&now);
    obj["enabled"] = s_state.enabled;
    obj["managerActive"] = s_mgr != nullptr;
    obj["maxPools"] = hc::MAX_POOLS_BOARD; // v2 final (item 11), additive
    obj["sv2MaxSessions"] = HC_SV2_MAX_SESSIONS; // rc6 (X-03), additive
    obj["defaultsActive"] = hc::defaultsActive(); // rc.2 (item 14): donation defaults still in use
    obj["timeValid"] = now >= 1700000000;
    if (now >= 1700000000) {
        LocalTime lt = ukLocal(now);
        char buf[32];
        snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d %s", lt.year, lt.month, lt.day, lt.minuteOfDay / 60,
                 lt.minuteOfDay % 60, lt.bst ? "BST" : "GMT");
        obj["localTime"] = buf;
        obj["weekday"] = lt.wday;
    }
    obj["activeSchedule"] = activeScheduleIndex();
    obj["activeScheduleName"] = s_activeName;
    obj["activePerf"] = hc::activePerfIndex();
    obj["activePerfName"] = s_activePerfName;
    guardToJson(obj["safe"].to<JsonObject>());
    Board *board = SYSTEM_MODULE.getBoard();
    if (board) {
        obj["frequency"] = board->getAsicFrequency();
        obj["coreVoltage"] = board->getAsicVoltageMillis();
        obj["baseFrequency"] = board->getBaseAsicFrequency();
        obj["baseCoreVoltage"] = board->getBaseAsicVoltageMillis();
        obj["maxFrequency"] = board->getHcMaxFrequency();
        obj["minCoreVoltage"] = board->getHcMinVoltageMillis();
        obj["maxCoreVoltage"] = board->getHcMaxVoltageMillis();
    }
    obj["hashrateGh"] = SYSTEM_MODULE.getCurrentHashrate();
    obj["recheckMin"] = s_state.recheckMin;
    if (s_mgr) {
        obj["mode"] = "percentage";
        JsonArray a = obj["activeSlots"].to<JsonArray>();
        for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) a.add(s_mgr->getActiveSlot(ch) + 1);
        float hr = SYSTEM_MODULE.getCurrentHashrate();
        obj["pool1Gh"] = hr * s_mgr->getActivePoolBalance(0) / 100.0f;
        obj["pool2Gh"] = hr * s_mgr->getActivePoolBalance(1) / 100.0f;
        JsonArray pools = obj["pools"].to<JsonArray>();
        if (!s_mgr->poolsToJson(pools)) {
            obj["busy"] = true; // manager busy: the web UI keeps its previous pool list
        } else {
            // beta4: pool display names for the dashboard (outside the manager lock)
            char name[48];
            for (JsonObject p : pools) {
                int slot = (p["pool"] | 0) - 1;
                if (slot < 0 || slot >= NUM_POOLS) continue;
                slotName(slot, name, sizeof(name));
                p["name"] = name;
            }
        }
    }
    lcdToJson(obj["lcd"].to<JsonObject>());
}

static int findActiveSchedule(time_t now)
{
    if (now < 1700000000) return -1;
    LocalTime lt = ukLocal(now);
    for (int i = 0; i < s_state.numSched; i++) {
        const ScheduleCfg &s = s_state.sched[i];
        if (!s.enabled) continue;
        if (scheduleMatches(s.days, s.start, s.end, lt.wday, lt.minuteOfDay)) return i;
    }
    return -1;
}

// item 12a: active hashing-profile / pause schedule (first enabled match), -1 = none
static int s_activePerf = -1;

static int findActivePerf(time_t now)
{
    if (now < 1700000000) return -1;
    LocalTime lt = ukLocal(now);
    for (int i = 0; i < s_state.numPerf; i++) {
        const PerfCfg &s = s_state.perf[i];
        if (!s.enabled) continue;
        if (scheduleMatches(s.days, s.start, s.end, lt.wday, lt.minuteOfDay)) return i;
    }
    return -1;
}
int activePerfIndex() { return s_activePerf; }

static void evaluateSchedules(bool force)
{
    time_t now = 0;
    time(&now);
    // safe mode: no schedules (no frequency/voltage override, base settings only)
    int idx = safeMode() ? -1 : findActiveSchedule(now);
    int pidx = safeMode() ? -1 : findActivePerf(now);
    if (!force && idx == s_activeSched && pidx == s_activePerf) return;

    // safety: never touch frequency/voltage while the board reports a fault (overheat,
    // VR fault, ...). The stock protection stays in charge; we retry on the next tick.
    Board::Error err = SYSTEM_MODULE.getBoardError();
    if (err != Board::Error::NONE && err != Board::Error::COINBASE_VERIFY_FAULT) {
        static int64_t lastWarn = 0;
        if (esp_timer_get_time() - lastWarn > 60LL * 1000000LL) {
            ESP_LOGW(TAG, "board fault active, schedule change deferred");
            lastWarn = esp_timer_get_time();
        }
        s_reload = true; // retry (incl. forced re-apply) once the fault is gone
        return;
    }
    s_activeSched = idx;
    s_activePerf = pidx;

    Board *board = SYSTEM_MODULE.getBoard();
    const ScheduleCfg *s = idx >= 0 ? &s_state.sched[idx] : nullptr;
    snprintf(s_activeName, sizeof(s_activeName), "%s", s ? s->name : "");
    ESP_LOGI(TAG, "schedule: %s", s ? s->name : "(base settings)");

    // item 12a: frequency / voltage / pause come from the hashing-profile schedules, independent of the pool split
    const PerfCfg *pf = pidx >= 0 ? &s_state.perf[pidx] : nullptr;
    snprintf(s_activePerfName, sizeof(s_activePerfName), "%s", pf ? pf->name : "");
    if (board && !(pf && pf->pause)) {
        board->setHcOverride(pf ? pf->freq : 0, pf ? pf->mv : 0);
    }
    // v2: pause-hashing schedule (ASICs off, web UI + LCD on; resumes with a clean restart)
    v2PauseEvaluate(pf && pf->pause, pf ? pf->name : "", pf ? pf->end : 0);
    if (s_mgr) {
        const PoolProfile &p = (s && s->hasProfile) ? s->profile : s_state.base;
        s_mgr->applyProfile(p);
    }
}

// TCP reachability check (connect only, no stratum handshake). Runs on the service task.
bool probeTcp(const char *host, uint16_t port, int timeoutMs)
{
    if (!host || !host[0] || !port) return false;
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = nullptr;
    char portStr[8];
    snprintf(portStr, sizeof(portStr), "%u", (unsigned) port);
    if (getaddrinfo(host, portStr, &hints, &res) != 0 || !res) {
        return false;
    }
    int sock = socket(res->ai_family, res->ai_socktype, 0);
    bool ok = false;
    if (sock >= 0) {
        int flags = fcntl(sock, F_GETFL, 0);
        fcntl(sock, F_SETFL, flags | O_NONBLOCK);
        int r = connect(sock, res->ai_addr, res->ai_addrlen);
        if (r == 0) {
            ok = true;
        } else if (errno == EINPROGRESS) {
            fd_set wfds;
            FD_ZERO(&wfds);
            FD_SET(sock, &wfds);
            struct timeval tv = {timeoutMs / 1000, (timeoutMs % 1000) * 1000};
            if (select(sock + 1, NULL, &wfds, NULL, &tv) > 0) {
                int err = 0;
                socklen_t len = sizeof(err);
                getsockopt(sock, SOL_SOCKET, SO_ERROR, &err, &len);
                ok = err == 0;
            }
        }
        close(sock);
    }
    freeaddrinfo(res);
    return ok;
}

extern "C" bool hcProbeTcpGlobal(const char *host, int port) { return probeTcp(host, (uint16_t) port, 4000); }

static ProbeReq s_probes[STRATUM_MAX_CONN]; // ~2.5KB, static to keep the task stack small

static void task(void *)
{
    int tick = 0;
    for (;;) {
        if (POWER_MANAGEMENT_MODULE.isShutdown()) {
            if (s_bestDirty) bestFlush();
            if (s_flushAllReq || v2FlushPending()) v2DoFlush();
            s_flushAllReq = false;
            s_flushAllDone = s_flushAllDone + 1;
            // v2: paused by a schedule - keep checking whether the pause is over (resume = restart)
            if (v2Paused() && tick % 3 == 0) {
                time_t now = 0;
                time(&now);
                int pi = findActivePerf(now); // item 12a
                const PerfCfg *s = pi >= 0 ? &s_state.perf[pi] : nullptr;
                v2PauseEvaluate(s && s->pause, s ? s->name : "", s ? s->end : 0);
            }
            tick++;
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));
            continue;
        }

        bool force = false;
        if (s_reload) {
            s_reload = false;
            loadState(s_state);
            if (s_mgr) s_mgr->setRecheckMinutes(s_state.recheckMin);
            force = true;
        }
        if (force || tick % 3 == 0) {
            evaluateSchedules(force);
        }

        if (s_mgr) {
            int np = s_mgr->supervise(s_probes, STRATUM_MAX_CONN);
            for (int i = 0; i < np; i++) {
                const ProbeReq &r = s_probes[i];
                int reachable = -1;
                for (int c = 0; c < r.n; c++) {
                    if (probeTcp(r.host[c], r.port[c], 4000)) { reachable = c; break; }
                }
                ESP_LOGI(TAG, "recheck connection %d: %s", r.ch + 1, reachable >= 0 ? "reachable" : "unreachable");
                s_mgr->probeResult(r.ch, r.gen, reachable);
            }
            for (int ch = 0; ch < STRATUM_MAX_CONN; ch++) s_activeSlot[ch] = s_mgr->getActiveSlot(ch);
        }
        // beta5: alerts, quiet hours, chart history
        {
            setChannelSlots(s_activeSlot);
            static int eff[NUM_POOLS];
            bool haveEff = s_mgr && s_mgr->effSnapshot(eff);
            static int lastEff[NUM_POOLS] = {1000, 0, 0, 0, 0, 0};
            if (haveEff) memcpy(lastEff, eff, sizeof(eff));
            beta5Service(tick, s_mgr ? lastEff : nullptr);
        }

        // beta4: uploaded images for the running LCD (flash reads on this internal-RAM stack),
        // only once WiFi / web / mining are up
        if (lcdAppReady()) {
            splashRuntimeService();
            logoRuntimeService();
        }
        if (tick % 6 == 0) refreshChannelWorkers();

        int64_t nowUs = esp_timer_get_time();
        bool flushAll = s_flushAllReq;
        if (flushAll || s_bestForceFlush || (s_bestDirty && (nowUs - s_lastFlushUs) > FLUSH_INTERVAL_US) ||
            (s_allTimeDirty && (nowUs - s_lastFlushUs) > ALLTIME_FLUSH_US)) {
            bestFlush();
        }
        // v2: long history (flash), block log, tags, coin price task
        v2Service(tick);
        if (flushAll) {
            v2DoFlush();
            s_flushAllReq = false;
            s_flushAllDone = s_flushAllDone + 1;
        }
        // v2: auto reboot every N hours (off by default)
        if (tick % 12 == 0 && autoRebootDue(v2AutoRebootHours(), nowUs / 1000000LL)) {
            ESP_LOGW(TAG, "auto reboot: %d h of uptime reached", v2AutoRebootHours());
            bestFlush();
            v2DoFlush();
            Config::flushAndWait(2000);
            POWER_MANAGEMENT_MODULE.restart();
        }

        tick++;
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));
    }
}

void serviceStart()
{
    s_lastFlushUs = esp_timer_get_time();
    // internal RAM stack on purpose: this task writes to flash (NVS)
    xTaskCreate(task, "hashchaser", 7168, NULL, 3, &s_task);
    hc::bf::start(); // rc9: Block-Found Auto Pool Switch checker
}

bool serviceFlushAll(int timeoutMs)
{
    if (!s_task) return true;
    uint32_t before = s_flushAllDone;
    s_flushAllReq = true;
    xTaskNotifyGive(s_task);
    for (int t = 0; t < timeoutMs; t += 50) {
        if (s_flushAllDone != before) return true;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return false;
}

} // namespace hc
