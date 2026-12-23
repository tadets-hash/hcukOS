// hcukOS beta5 - alerts, block templates, connection uptime, quiet hours, chart history, UI prefs,
// settings backup. See hc_beta5.h.
// Memory: templates ~1.3 KB + alerts ~1 KB internal RAM; history rings ~215 KB PSRAM
// (24 h of 10 s samples + 7 d of 10-minute buckets) + 2.4 KB hourly ring (PSRAM, NVS copy).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_beta5.h"
#include "hc_alerthook.h"
#include "hc_v2.h"
#include "hc_v2fw.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"
#include "nvs.h"

#include "global_state.h"
#include "hc_addr.h"
#include "hc_coinbase.h"
#include "hc_coin.h"
#include "hc_config.h"
#include "hc_version.h"
#include "macros.h"
#include "nvs_config.h"
#include "utils.h"

extern "C" {
#include "libbase58.h"
}

#include "crt_bundle.h"

static const char *TAG = "hc_beta5";

namespace hc {

static inline bool timeValidNow(time_t now) { return now >= 1700000000; }
static inline uint32_t upS() { return (uint32_t) (esp_timer_get_time() / 1000000LL); }

uint32_t sessionUptimeS() { return upS(); }

// ================================================================== templates
struct TplView {
    bool valid;
    uint32_t ts;      // unix (0 = clock not synced)
    uint32_t up;      // uptime at decode
    uint32_t height;
    uint64_t totalSat;
    uint64_t payoutSat;
    uint64_t opSat;
    uint16_t nOut;
    uint16_t nOpRet;
    uint8_t spkType;
    bool witnessCommit;
    char tag[TPL_TAG_LEN];
    char addr[24];    // shortened payout address (never the full address in the API)
    char opLabel[64];
};
static pthread_mutex_t s_tplMutex = PTHREAD_MUTEX_INITIALIZER;
static TplView s_tpl[NUM_SLOTS];
static TplInfo s_tplScratch; // decoded under s_tplMutex (keeps the stratum task stack small)
static volatile int s_chanSlot[NUM_SLOTS] = {0, 1, 2, 3, 4, 5};

void templateClear(int ch)
{
    if (ch < 0 || ch >= NUM_SLOTS) return;
    PThreadGuard g(s_tplMutex);
    s_tpl[ch].valid = false;
}

struct JobHeightEnt { char jobId[32]; uint32_t height; uint64_t payoutSat; };
static const int JOB_HIST_N = 8;
static JobHeightEnt s_jobHist[NUM_SLOTS][JOB_HIST_N] = {};
static uint8_t s_jobHistHead[NUM_SLOTS] = {};

void templateUpdate(int ch, const char *coinb1, const char *coinb2, int en1Len, int en2Len, const char *jobId)
{
    if (ch < 0 || ch >= NUM_SLOTS || !coinb1 || !coinb2) return;
    time_t now = 0;
    time(&now);
    PThreadGuard g(s_tplMutex);
    TplInfo &t = s_tplScratch;
    if (!decodeTemplate(coinb1, coinb2, en1Len, en2Len, t)) {
        return; // keep the previous template
    }
    TplView &v = s_tpl[ch];
    v.valid = true;
    v.ts = timeValidNow(now) ? (uint32_t) now : 0;
    v.up = upS();
    v.height = t.height;
    v.totalSat = t.totalSat;
    v.payoutSat = t.payoutSat;
    v.opSat = t.opSat;
    v.nOut = (uint16_t) t.nOut;
    v.nOpRet = (uint16_t) t.nOpReturn;
    v.spkType = (uint8_t) spkType(t.payoutSpk, t.payoutSpkLen);
    v.witnessCommit = t.witnessCommit;
    memcpy(v.tag, t.tag, sizeof(v.tag));
    v.tag[sizeof(v.tag) - 1] = 0;
    char full[100];
    if (t.payoutSpkLen <= TPL_SPK_MAX && spkToAddress(t.payoutSpk, t.payoutSpkLen, full, sizeof(full))) {
        shortAddr(full, v.addr, sizeof(v.addr));
    } else {
        snprintf(v.addr, sizeof(v.addr), "%s", t.payoutIdx >= 0 ? spkTypeName(v.spkType) : "");
    }
    if (t.nOpReturn) opReturnLabel(t.opData, t.opLen, v.opLabel, sizeof(v.opLabel));
    else v.opLabel[0] = 0;
    if (jobId && jobId[0]) {
        JobHeightEnt &je = s_jobHist[ch][s_jobHistHead[ch] % JOB_HIST_N];
        snprintf(je.jobId, sizeof(je.jobId), "%s", jobId);
        je.height = t.height;
        je.payoutSat = t.payoutSat;
        s_jobHistHead[ch] = (uint8_t) ((s_jobHistHead[ch] + 1) % JOB_HIST_N);
    }
}

// ================================================================== coin (beta6)
// per connection: manual override / auto-detection, refreshed by the service task (every 5 s) so
// the HTTP / LCD paths only read two bytes and never touch NVS or the manager lock
static volatile uint8_t s_coinId[NUM_SLOTS] = {COIN_UNKNOWN, COIN_UNKNOWN, COIN_UNKNOWN, COIN_UNKNOWN, COIN_UNKNOWN, COIN_UNKNOWN};
static volatile uint8_t s_coinSrc[NUM_SLOTS] = {0};
static volatile uint8_t s_coinOvr[NUM_SLOTS] = {0};

static void coinRefresh()
{
    time_t now = 0;
    time(&now);
    // v2.0.0-alpha.2: the coin follows the LIVE connection (the host / user a connection really uses now: current
    // pool, backup after a failover, a pool just edited, the stock pool 1/2 in the other manager modes), not the
    // saved slot of the multi-pool page. A changed connection drops its old job template (stale height / payout).
    static char lastHost[NUM_SLOTS][64];
    static char lastUser[NUM_SLOTS][64];
    bool hcMgr = STRATUM_MANAGER && STRATUM_MANAGER->isHcManager();
    for (int ch = 0; ch < NUM_SLOTS; ch++) {
        int slot = s_chanSlot[ch];
        if (slot < 0 || slot >= NUM_SLOTS) continue;
        char host[64] = "", user[64] = "";
        if (STRATUM_MANAGER) {
            STRATUM_MANAGER->copyHost(ch, host, sizeof(host));
            STRATUM_MANAGER->copyUser(ch, user, sizeof(user));
        }
        if (coinConnChanged(lastHost[ch], sizeof(lastHost[ch]), lastUser[ch], sizeof(lastUser[ch]), host, user)) {
            templateClear(ch);
        }
        char name[25] = "";
        int ovr = COIN_AUTO;
        char tagBuf[sizeof(TplView::tag)] = ""; // v2 final: coinbase text, copied under the template lock
        if (hcMgr) {
            // pool name / manual coin belong to the multi-pool slot; the name only counts while the connection is on
            // that slot's primary host (not on its backup)
            SlotCfg sc;
            loadSlot(slot, sc);
            if (sc.host && !strncasecmp(sc.host, host, sizeof(host) - 1)) {
                char k[24];
                snprintf(k, sizeof(k), "hc_s%d_name", slot + 1);
                char *nm = Config::cfgGetStrAlloc(k, "");
                snprintf(name, sizeof(name), "%s", nm ? nm : "");
                free(nm);
            }
            freeSlot(sc);
            ovr = slotCoin(slot);
        }
        CoinSignals sg;
        sg.host = host;
        sg.name = name;
        sg.user = user;
        sg.override_ = ovr;
        sg.tag = tagBuf;
        sg.nowUnix = timeValidNow(now) ? (uint32_t) now : 0;
        {
            PThreadGuard g(s_tplMutex);
            const TplView &v = s_tpl[ch];
            sg.tplValid = v.valid;
            sg.height = v.height;
            sg.totalSat = v.totalSat;
            sg.payoutSpkType = v.spkType;
            sg.witnessCommit = v.witnessCommit;
            memcpy(tagBuf, v.tag, sizeof(tagBuf)); tagBuf[sizeof(tagBuf) - 1] = 0;
        }
        CoinResult r = detectCoin(sg);
        s_coinId[ch] = r.id;
        s_coinSrc[ch] = r.src;
        s_coinOvr[ch] = (uint8_t) sg.override_;
    }
}

const char *coinTickerForChannel(int ch) { return ch >= 0 && ch < NUM_SLOTS ? coinTicker(s_coinId[ch]) : "?"; }
uint8_t coinIdForChannel(int ch) { return ch >= 0 && ch < NUM_SLOTS ? s_coinId[ch] : (uint8_t) COIN_UNKNOWN; }

bool templateBlockInfo(int ch, uint32_t *height, uint64_t *payoutSat)
{
    if (ch < 0 || ch >= NUM_SLOTS) return false;
    PThreadGuard g(s_tplMutex);
    const TplView &v = s_tpl[ch];
    if (!v.valid) return false;
    if (height) *height = v.height;
    if (payoutSat) *payoutSat = v.payoutSat;
    return true;
}

bool templateBlockInfoForJob(int ch, const char *jobId, uint32_t *height, uint64_t *payoutSat)
{
    if (ch < 0 || ch >= NUM_SLOTS) return false;
    PThreadGuard g(s_tplMutex);
    if (jobId && jobId[0]) {
        for (int i = 0; i < JOB_HIST_N; i++) {
            int idx = (s_jobHistHead[ch] + JOB_HIST_N - 1 - i) % JOB_HIST_N;
            if (s_jobHist[ch][idx].jobId[0] && !strcmp(s_jobHist[ch][idx].jobId, jobId)) {
                if (height) *height = s_jobHist[ch][idx].height;
                if (payoutSat) *payoutSat = s_jobHist[ch][idx].payoutSat;
                return true;
            }
        }
    }
    if (!s_tpl[ch].valid) return false;
    if (height) *height = s_tpl[ch].height;
    if (payoutSat) *payoutSat = s_tpl[ch].payoutSat;
    return true;
}
uint64_t coinUnitsForChannel(int ch)
{
    int id = ch >= 0 && ch < NUM_SLOTS ? s_coinId[ch] : COIN_BTC;
    return coinUnitsPerCoin(id == COIN_UNKNOWN ? COIN_BTC : id);
}

void templatesToJson(JsonObject obj)
{
    static TplView copy[NUM_SLOTS]; // HTTP handlers are serialized by ConGuard per request; guarded below
    static pthread_mutex_t copyMutex = PTHREAD_MUTEX_INITIALIZER;
    PThreadGuard cg(copyMutex);
    {
        PThreadGuard g(s_tplMutex);
        memcpy(copy, s_tpl, sizeof(copy));
    }
    uint32_t up = upS();
    JsonArray arr = obj["templates"].to<JsonArray>();
    for (int ch = 0; ch < NUM_SLOTS; ch++) {
        JsonObject o = arr.add<JsonObject>();
        o["connection"] = ch + 1;
        o["pool"] = s_chanSlot[ch] + 1;
        o["valid"] = copy[ch].valid;
        o["coin"] = coinTickerForChannel(ch);
        o["coinSource"] = coinSrcName(s_coinSrc[ch]);
        o["coinManual"] = s_coinOvr[ch] != COIN_AUTO;
        o["unitsPerCoin"] = coinUnitsForChannel(ch);
        if (!copy[ch].valid) continue;
        const TplView &v = copy[ch];
        o["ageS"] = up - v.up;
        o["height"] = v.height;
        o["rewardSat"] = v.totalSat;
        o["outputs"] = v.nOut;
        o["tag"] = v.tag;
        o["payoutAddr"] = v.addr;
        o["payoutType"] = spkTypeName(v.spkType);
        o["payoutSat"] = v.payoutSat;
        o["opReturns"] = v.nOpRet;
        if (v.nOpRet) {
            o["opReturn"] = v.opLabel;
            o["opReturnSat"] = v.opSat;
        }
    }
}

// ================================================================== connections
static volatile int64_t s_connSinceUs[NUM_SLOTS] = {0};

void connEvent(int ch, bool connected)
{
    if (ch < 0 || ch >= NUM_SLOTS) return;
    s_connSinceUs[ch] = connected ? esp_timer_get_time() : 0;
    if (!connected) templateClear(ch);
}

uint32_t connUptimeS(int ch)
{
    if (ch < 0 || ch >= NUM_SLOTS) return 0;
    int64_t s = s_connSinceUs[ch];
    return s ? (uint32_t) ((esp_timer_get_time() - s) / 1000000LL) : 0;
}

// ================================================================== history
static const int FAST_PERIOD_S = 10;
static const int FAST_N = 24 * 3600 / FAST_PERIOD_S; // 8640
static const int TENMIN_N = 7 * 24 * 6;               // 1008
static const int REJ_N = 512;
struct RejEvent { uint32_t up; uint8_t slot; uint8_t rsv[3]; };

static pthread_mutex_t s_histMutex = PTHREAD_MUTEX_INITIALIZER;
static HistRing s_fast;   // ts = uptime seconds
static HistRing s_tenMin; // ts = unix seconds
static HistAcc s_accTen, s_accHour;
static HourlyStore *s_hourly = nullptr; // PSRAM, persisted to NVS
static RejEvent *s_rej = nullptr;
static int s_rejHead = 0, s_rejCount = 0;
static volatile bool s_hourlyDirty = false;
static int s_hourlySkipped = 0;
static size_t s_histBytes = 0;

void rejectEvent(int ch)
{
    if (ch < 0 || ch >= NUM_SLOTS || !s_rej) return;
    PThreadGuard g(s_histMutex);
    RejEvent &e = s_rej[s_rejHead];
    e.up = upS();
    e.slot = (uint8_t) s_chanSlot[ch];
    s_rejHead = (s_rejHead + 1) % REJ_N;
    if (s_rejCount < REJ_N) s_rejCount++;
}

static void hourlyLoad()
{
    nvs_handle_t h;
    if (nvs_open("hchist", NVS_READONLY, &h) != ESP_OK) return;
    size_t len = sizeof(HourlyStore);
    HourlyStore *tmp = (HourlyStore *) heap_caps_malloc(sizeof(HourlyStore), MALLOC_CAP_SPIRAM);
    if (tmp && nvs_get_blob(h, "hourly", tmp, &len) == ESP_OK && len == sizeof(HourlyStore) && tmp->valid()) {
        memcpy(s_hourly, tmp, sizeof(HourlyStore));
        ESP_LOGI(TAG, "hourly history loaded (%d h)", s_hourly->count);
    }
    free(tmp);
    nvs_close(h);
}

// NVS is shared with every setting: only write while plenty of entries are free
static const size_t HOURLY_MIN_FREE_ENTRIES = 160;

static void hourlyFlush()
{
    nvs_stats_t st;
    if (nvs_get_stats(NULL, &st) == ESP_OK && st.free_entries < HOURLY_MIN_FREE_ENTRIES) {
        if (s_hourlySkipped++ % 24 == 0)
            ESP_LOGW(TAG, "NVS nearly full (%u free entries): hourly chart history kept in RAM only",
                     (unsigned) st.free_entries);
        s_hourlyDirty = false;
        return;
    }
    static HourlyStore copy; // service task only
    {
        PThreadGuard g(s_histMutex);
        memcpy(&copy, s_hourly, sizeof(copy));
        s_hourlyDirty = false;
    }
    nvs_handle_t h;
    if (nvs_open("hchist", NVS_READWRITE, &h) != ESP_OK) return;
    esp_err_t err = nvs_set_blob(h, "hourly", &copy, sizeof(copy));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) ESP_LOGE(TAG, "hourly history save failed: %s", esp_err_to_name(err));
}

static void histInit()
{
    size_t fastB = sizeof(HistSample) * FAST_N, tenB = sizeof(HistSample) * TENMIN_N;
    HistSample *f = (HistSample *) heap_caps_calloc(FAST_N, sizeof(HistSample), MALLOC_CAP_SPIRAM);
    HistSample *t = (HistSample *) heap_caps_calloc(TENMIN_N, sizeof(HistSample), MALLOC_CAP_SPIRAM);
    s_hourly = (HourlyStore *) heap_caps_calloc(1, sizeof(HourlyStore), MALLOC_CAP_SPIRAM);
    s_rej = (RejEvent *) heap_caps_calloc(REJ_N, sizeof(RejEvent), MALLOC_CAP_SPIRAM);
    if (!f || !t || !s_hourly || !s_rej) {
        ESP_LOGE(TAG, "no PSRAM for the chart history - disabled");
        free(f); free(t); free(s_hourly); free(s_rej);
        s_hourly = nullptr; s_rej = nullptr;
        return;
    }
    s_fast.init(f, FAST_N);
    s_tenMin.init(t, TENMIN_N);
    s_hourly->reset();
    hourlyLoad();
    s_histBytes = fastB + tenB + sizeof(HourlyStore) + sizeof(RejEvent) * REJ_N;
    ESP_LOGI(TAG, "chart history: %u bytes PSRAM", (unsigned) s_histBytes);
}

static uint16_t clampU16(float v) { return v <= 0 ? 0 : v >= 65534 ? 65534 : (uint16_t) lroundf(v); }
static int16_t tempT10(float c) { return (c > -100 && c < 300) ? (int16_t) lroundf(c * 10) : 0; }

// effPermille[slot]: effective share per configured pool (from the manager), nullptr = stock mode
static void histSample(const int *effPermilleBySlot)
{
    if (!s_hourly) return;
    float gh = SYSTEM_MODULE.getCurrentHashrate();
    HistSample s{};
    s.ts = upS();
    s.total = clampU16(gh);
    for (int i = 0; i < NUM_SLOTS; i++) {
        int e = effPermilleBySlot ? effPermilleBySlot[i] : (i == 0 ? 1000 : 0);
        s.pool[i] = clampU16(gh * (float) e / 1000.0f);
    }
    s.asic = tempT10(POWER_MANAGEMENT_MODULE.getChipTempMax());
    s.vr = tempT10(POWER_MANAGEMENT_MODULE.getVRTemp());
    time_t now = 0;
    time(&now);
    bool hrPending = false;
    HistSample hrDone{};
    {
    PThreadGuard g(s_histMutex);
    s_fast.push(s);
    if (timeValidNow(now)) {
        HistSample u = s, done;
        u.ts = (uint32_t) now;
        if (s_accTen.add(u, 600, done)) s_tenMin.push(done);
        if (s_accHour.add(u, 3600, done)) {
            HourlyRec r;
            r.total = done.total;
            for (int i = 0; i < NUM_SLOTS; i++) r.pool[i] = done.pool[i];
            if (s_hourly->push(done.ts, r)) s_hourlyDirty = true;
            hrPending = true;
            hrDone = done;
        }
    }
    }
    // v2: 30 days of hourly hashrate + temperatures (raw flash, own lock)
    if (hrPending) v2HrPush(hrDone.ts, hrDone.total, hrDone.asic, hrDone.vr);
}

struct OutPt { int64_t t; float total; float pool[NUM_SLOTS]; float asic; float vr; bool temps; };

static void writeSeries(JsonObject obj, const OutPt *pts, int n)
{
    JsonArray t = obj["t"].to<JsonArray>();
    JsonArray tot = obj["total"].to<JsonArray>();
    JsonArray pools = obj["pools"].to<JsonArray>();
    JsonArray pa[NUM_SLOTS];
    for (int i = 0; i < NUM_SLOTS; i++) pa[i] = pools.add<JsonArray>();
    JsonArray asic = obj["asic"].to<JsonArray>();
    JsonArray vr = obj["vr"].to<JsonArray>();
    for (int k = 0; k < n; k++) {
        const OutPt &p = pts[k];
        t.add(p.t);
        tot.add(lroundf(p.total));
        for (int i = 0; i < NUM_SLOTS; i++) pa[i].add(lroundf(p.pool[i]));
        if (p.temps) {
            asic.add(lroundf(p.asic * 10) / 10.0);
            vr.add(lroundf(p.vr * 10) / 10.0);
        } else {
            asic.add(nullptr);
            vr.add(nullptr);
        }
    }
}

static void writeSeries(JsonObject obj, const OutPt *pts, int n);
// v2: "30d" range - hourly points, per-pool split is not kept for 30 days (pools = 0)
static void histMonthJson(JsonObject obj, uint32_t now, uint32_t up)
{
    (void) up;
    JsonArray rej = obj["rejects"].to<JsonArray>();
    (void) rej;
    if (!now) {
        obj["error"] = "the 30 day view needs the clock (NTP)";
        writeSeries(obj, nullptr, 0);
        return;
    }
    const int MAXN = HR30_N;
    uint32_t *ts = (uint32_t *) heap_caps_malloc(MAXN * 4, MALLOC_CAP_SPIRAM);
    uint16_t *gh = (uint16_t *) heap_caps_malloc(MAXN * 2, MALLOC_CAP_SPIRAM);
    int16_t *as = (int16_t *) heap_caps_malloc(MAXN * 2, MALLOC_CAP_SPIRAM);
    int16_t *vr = (int16_t *) heap_caps_malloc(MAXN * 2, MALLOC_CAP_SPIRAM);
    OutPt *pts = (OutPt *) heap_caps_malloc(sizeof(OutPt) * MAXN, MALLOC_CAP_SPIRAM);
    int n = 0;
    if (ts && gh && as && vr && pts) {
        int m = v2HrSnapshot(now - 30u * 86400u, ts, gh, as, vr, MAXN);
        for (int i = 0; i < m; i++) {
            OutPt p{};
            p.t = ts[i];
            p.total = gh[i];
            p.temps = as[i] != HR_GAP && vr[i] != HR_GAP;
            p.asic = as[i] / 10.0f;
            p.vr = vr[i] / 10.0f;
            pts[n++] = p;
        }
        obj["hourlyPoints"] = n;
    } else {
        obj["error"] = "no memory";
    }
    writeSeries(obj, pts, n);
    free(ts); free(gh); free(as); free(vr); free(pts);
}

void histToJson(JsonObject obj, const char *range)
{
    time_t now = 0;
    time(&now);
    bool tv = timeValidNow(now);
    uint32_t up = upS();
    obj["range"] = range;
    obj["timeValid"] = tv;
    obj["now"] = tv ? (int64_t) now : (int64_t) 0;
    obj["uptime"] = up;
    if (!s_hourly) {
        obj["error"] = "history disabled (no PSRAM)";
        return;
    }
    int windowS = 3600, maxPts = 360;
    bool week = false;
    if (!strcmp(range, "3h")) windowS = 3 * 3600;
    else if (!strcmp(range, "24h")) windowS = 24 * 3600;
    else if (!strcmp(range, "7d")) { windowS = 7 * 24 * 3600; week = true; maxPts = 400; }
    obj["windowS"] = windowS;
    if (!strcmp(range, "30d")) {
        // v2: 30 days of hourly averages (hashrate + temperatures) from the long history
        obj["windowS"] = 30 * 24 * 3600;
        obj["step"] = 3600;
        histMonthJson(obj, tv ? (uint32_t) now : 0, up);
        return;
    }

    const int CAP = 1200;
    OutPt *pts = (OutPt *) heap_caps_malloc(sizeof(OutPt) * CAP, MALLOC_CAP_SPIRAM);
    if (!pts) { obj["error"] = "no memory"; return; }
    int n = 0;
    // unix time of an uptime-based sample (relative seconds when the clock is not synced: negative = ago)
    auto fastT = [&](uint32_t sUp) -> int64_t { return tv ? (int64_t) now - (int64_t) (up - sUp) : -(int64_t) (up - sUp); };
    {
        PThreadGuard g(s_histMutex);
        if (!week) {
            // newest samples inside the window, averaged down to <= maxPts
            int first = s_fast.count;
            while (first > 0 && (int64_t) up - (int64_t) s_fast.at(first - 1).ts <= windowS) first--;
            int avail = s_fast.count - first;
            int stride = histStride(avail, maxPts);
            obj["step"] = FAST_PERIOD_S * stride;
            for (int i = first; i < s_fast.count && n < CAP; i += stride) {
                OutPt p{};
                int m = 0;
                for (int j = i; j < i + stride && j < s_fast.count; j++, m++) {
                    const HistSample &s = s_fast.at(j);
                    p.total += s.total;
                    for (int q = 0; q < NUM_SLOTS; q++) p.pool[q] += s.pool[q];
                    p.asic += s.asic / 10.0f;
                    p.vr += s.vr / 10.0f;
                    p.t = fastT(s.ts);
                }
                if (!m) continue;
                p.total /= m;
                for (int q = 0; q < NUM_SLOTS; q++) p.pool[q] /= m;
                p.asic /= m;
                p.vr /= m;
                p.temps = true;
                pts[n++] = p;
            }
        } else if (tv) {
            // older part from the hourly ring (survives reboots), the rest from 10-minute buckets
            uint32_t from = (uint32_t) now - (uint32_t) windowS;
            uint32_t tenOldest = s_tenMin.count ? s_tenMin.at(0).ts : (uint32_t) now;
            for (int i = 0; i < s_hourly->count && n < CAP; i++) {
                uint32_t ts = s_hourly->tsAt(i);
                const HourlyRec &r = s_hourly->at(i);
                if (ts < from || ts >= tenOldest || r.total == HOURLY_GAP) continue;
                OutPt p{};
                p.t = ts;
                p.total = r.total;
                for (int q = 0; q < NUM_SLOTS; q++) p.pool[q] = r.pool[q] == HOURLY_GAP ? 0 : r.pool[q];
                // v2: temperatures of the older hours come from the long history
                p.temps = v2HrTemps(ts, p.asic, p.vr);
                pts[n++] = p;
            }
            int hourlyPts = n;
            int stride = histStride(s_tenMin.count, maxPts - hourlyPts > 100 ? maxPts - hourlyPts : 100);
            obj["step"] = 600 * stride;
            for (int i = 0; i < s_tenMin.count && n < CAP; i += stride) {
                OutPt p{};
                int m = 0;
                for (int j = i; j < i + stride && j < s_tenMin.count; j++) {
                    const HistSample &s = s_tenMin.at(j);
                    if (s.ts < from) continue;
                    p.total += s.total;
                    for (int q = 0; q < NUM_SLOTS; q++) p.pool[q] += s.pool[q];
                    p.asic += s.asic / 10.0f;
                    p.vr += s.vr / 10.0f;
                    p.t = s.ts;
                    m++;
                }
                if (!m) continue;
                p.total /= m;
                for (int q = 0; q < NUM_SLOTS; q++) p.pool[q] /= m;
                p.asic /= m;
                p.vr /= m;
                p.temps = true;
                pts[n++] = p;
            }
            obj["hourlyPoints"] = hourlyPts;
        }
        // rejected shares inside the window
        JsonArray rej = obj["rejects"].to<JsonArray>();
        for (int i = 0; i < s_rejCount; i++) {
            const RejEvent &e = s_rej[(s_rejHead - s_rejCount + i + REJ_N) % REJ_N];
            if ((int64_t) up - (int64_t) e.up > windowS) continue;
            JsonObject r = rej.add<JsonObject>();
            r["t"] = fastT(e.up);
            r["pool"] = e.slot + 1;
        }
    }
    writeSeries(obj, pts, n);
    free(pts);
}

// ================================================================== UI prefs (chart chips)
bool lcdFollowTheme()
{
    return Config::cfgGetBool("hc_lcd_thm", false);
}

void webThemeCopy(char *buf, size_t len)
{
    if (!buf || !len) return;
    char *t = Config::cfgGetStrAlloc("hc_web_thm", "hcukos");
    snprintf(buf, len, "%s", (t && t[0]) ? t : "hcukos");
    free(t);
}

void histPrefsToJson(JsonObject obj)
{
    char *c = Config::cfgGetStrAlloc("hc_ui_chart", "");
    char *r = Config::cfgGetStrAlloc("hc_ui_rng", "1h");
    char *wt = Config::cfgGetStrAlloc("hc_web_thm", "hcukos");
    char *sbp = Config::cfgGetStrAlloc("hc_sb_pos", "left");
    obj["chart"] = c ? c : "";
    obj["range"] = r ? r : "1h";
    obj["saved"] = c && c[0];
    obj["webTheme"] = (wt && wt[0]) ? wt : "hcukos";
    obj["lcdFollowTheme"] = Config::cfgGetBool("hc_lcd_thm", false);
    obj["sidebarEmblemOpacity"] = (int) Config::cfgGetU16("hc_sb_opa", 35);
    obj["sidebarEmblemPos"] = (sbp && sbp[0]) ? sbp : "left";
    {
        char *sbs = Config::cfgGetStrAlloc("hc_sb_size", "medium");
        obj["sidebarEmblemSize"] = (sbs && (!strcmp(sbs, "small") || !strcmp(sbs, "large"))) ? sbs : "medium";
        free(sbs);
    }
    free(c);
    free(r);
    free(wt);
    free(sbp);
}

bool histPrefsFromJson(JsonObjectConst in)
{
    // only changed values are written (every chip click lands here: keep NVS writes down)
    bool any = false;
    auto setIfChanged = [](const char *key, const char *v, const char *def) {
        char *cur = Config::cfgGetStrAlloc(key, def);
        bool same = cur && !strcmp(cur, v);
        free(cur);
        if (!same) Config::cfgSetStr(key, v);
    };
    const char *c = in["chart"] | (const char *) nullptr;
    if (c && strlen(c) < 160) { setIfChanged("hc_ui_chart", c, ""); any = true; }
    const char *r = in["range"] | (const char *) nullptr;
    if (r && (!strcmp(r, "1h") || !strcmp(r, "3h") || !strcmp(r, "24h") || !strcmp(r, "7d") || !strcmp(r, "30d"))) {
        setIfChanged("hc_ui_rng", r, "1h");
        any = true;
    }
    const char *wt = in["webTheme"] | (const char *) nullptr;
    if (wt && strlen(wt) > 0 && strlen(wt) < 24) {
        setIfChanged("hc_web_thm", wt, "hcukos");
        any = true;
    }
    if (in["lcdFollowTheme"].is<bool>()) {
        bool v = in["lcdFollowTheme"].as<bool>();
        if (Config::cfgGetBool("hc_lcd_thm", false) != v) Config::cfgSetBool("hc_lcd_thm", v);
        any = true;
    }
    if (!in["sidebarEmblemOpacity"].isNull()) {
        uint16_t opa = (uint16_t) clampInt(in["sidebarEmblemOpacity"].as<int>(), 5, 100);
        if (Config::cfgGetU16("hc_sb_opa", 35) != opa) Config::cfgSetU16("hc_sb_opa", opa);
        any = true;
    }
    const char *sbp = in["sidebarEmblemPos"] | (const char *) nullptr;
    if (sbp && (!strcmp(sbp, "left") || !strcmp(sbp, "center") || !strcmp(sbp, "right"))) {
        setIfChanged("hc_sb_pos", sbp, "left");
        any = true;
    }
    {
        const char *sbs = in["sidebarEmblemSize"] | (const char *) nullptr;
        if (sbs && (!strcmp(sbs, "small") || !strcmp(sbs, "medium") || !strcmp(sbs, "large"))) {
            setIfChanged("hc_sb_size", sbs, "medium");
            any = true;
        }
    }
    return any;
}

// ================================================================== quiet hours
static volatile bool s_quiet = false;
static volatile bool s_quietOta = false;
struct QuietCfg { bool en; uint8_t days; uint16_t start, end; bool wake; };
static QuietCfg s_qcfg{false, 0x7f, 23 * 60, 7 * 60, true};
static bool s_qWakeBest = false; // rc.4 (item 7): wake the LCD for a NEW ALL-TIME BEST during quiet hours (default off)

static void quietLoad()
{
    s_qcfg.en = Config::cfgGetBool("hc_qh_en", false);
    s_qcfg.days = (uint8_t) Config::cfgGetU16("hc_qh_d", 0x7f);
    s_qcfg.start = Config::cfgGetU16("hc_qh_s", 23 * 60);
    s_qcfg.end = Config::cfgGetU16("hc_qh_e", 7 * 60);
    s_qcfg.wake = Config::cfgGetBool("hc_qh_wk", true);
    s_qWakeBest = Config::cfgGetBool("hc_qh_wb", false); // rc.4 (item 7)
}

void quietOtaOverride(bool active) { s_quietOta = active; }
bool quietOtaActive() { return s_quietOta; }
bool quietNow() { return s_quiet && !s_quietOta; }

void quietToJson(JsonObject obj)
{
    obj["enabled"] = s_qcfg.en;
    obj["days"] = s_qcfg.days;
    obj["start"] = s_qcfg.start;
    obj["end"] = s_qcfg.end;
    obj["wakeOnBlock"] = s_qcfg.wake;
    obj["wakeOnBest"] = s_qWakeBest; // rc.4 (item 7)
    obj["active"] = (bool) s_quiet;
    obj["mode"] = "off"; // NerdQX backlight is on/off only (no PWM dimming)
}

bool quietFromJson(JsonObjectConst in)
{
    if (in["enabled"].is<bool>()) Config::cfgSetBool("hc_qh_en", in["enabled"].as<bool>());
    if (!in["days"].isNull()) Config::cfgSetU16("hc_qh_d", (uint16_t) (in["days"].as<int>() & 0x7f));
    if (!in["start"].isNull()) Config::cfgSetU16("hc_qh_s", (uint16_t) clampInt(in["start"].as<int>(), 0, 1439));
    if (!in["end"].isNull()) Config::cfgSetU16("hc_qh_e", (uint16_t) clampInt(in["end"].as<int>(), 0, 1440));
    if (in["wakeOnBlock"].is<bool>()) Config::cfgSetBool("hc_qh_wk", in["wakeOnBlock"].as<bool>());
    if (in["wakeOnBest"].is<bool>()) Config::cfgSetBool("hc_qh_wb", in["wakeOnBest"].as<bool>()); // rc.4 (item 7)
    quietLoad();
    return true;
}

static void quietService()
{
    time_t now = 0;
    time(&now);
    bool tv = timeValidNow(now);
    LocalTime lt = ukLocal(tv ? now : 0);
    s_quiet = quietActive(s_qcfg.en, s_qcfg.days, s_qcfg.start, s_qcfg.end, tv, lt.wday, lt.minuteOfDay);
}

// ================================================================== alerts
struct AlertCfg {
    bool block = true;   // possible block: LCD + web
    uint8_t best = BEST_ALERT_ALLTIME_24H;
    bool lcd = true;
    bool web = true;
    bool hook = false;
    bool hookBlock = true, hookBest = true;
};
static AlertCfg s_acfg;
static char *s_hookUrl = nullptr; // guarded by s_alertMutex

struct AlertRec {
    uint32_t seq;
    uint8_t type;
    uint8_t ch, slot;
    bool named;      // names resolved by the service task
    double diff, other;
    uint32_t ts, uptimeS;
    char worker[24];
    char pool[24];
    char coin[8];
};
static const int ALERT_N = 8;
static pthread_mutex_t s_alertMutex = PTHREAD_MUTEX_INITIALIZER;
static AlertRec s_alerts[ALERT_N];
static AlertRec s_lcdLatchedRec{};
static uint32_t s_alertSeq = 0;       // last seq used
static volatile uint32_t s_lcdSeq = 0; // last seq published to the LCD (names resolved)
static uint32_t s_hookSeq = 0;
static AlertDecider s_decider;
static QueueHandle_t s_hookQueue = nullptr;
struct HookMsg { char text[320]; uint8_t type; };
// v2.0.0-alpha.3: what happened to the last outbound message (shown in the Alerts card)
struct HookLast { uint8_t state = 0; uint8_t type = 0; uint8_t attempts = 0; int http = 0; int err = 0; uint32_t uptimeS = 0; char reason[64] = ""; };
enum { HL_NONE = 0, HL_SKIPPED, HL_QUEUED, HL_SENT, HL_RETRYING, HL_FAILED };
static HookLast s_hookLast; // guarded by s_alertMutex
static void hookLastSet(uint8_t state, uint8_t type, uint8_t attempts, int http, int err, const char *reason)
{
    PThreadGuard g(s_alertMutex);
    s_hookLast.state = state; s_hookLast.type = type; s_hookLast.attempts = attempts;
    s_hookLast.http = http; s_hookLast.err = err; s_hookLast.uptimeS = upS();
    snprintf(s_hookLast.reason, sizeof(s_hookLast.reason), "%s", reason ? reason : "");
}
static HookCfg hookCfgNow()
{
    HookCfg c;
    c.hook = s_acfg.hook; c.hookBlock = s_acfg.hookBlock; c.hookBest = s_acfg.hookBest;
    PThreadGuard g(s_alertMutex);
    c.urlSet = s_hookUrl && s_hookUrl[0];
    return c;
}
const char *alertHookGateText(int type)
{
    return hookGateText(hookGate(hookCfgNow(), type), type);
}

static void alertLoad()
{
    s_acfg.block = Config::cfgGetBool("hc_al_pb", true);
    s_acfg.best = (uint8_t) Config::cfgGetU16("hc_al_nb", BEST_ALERT_ALLTIME_24H);
    if (s_acfg.best > BEST_ALERT_ALLTIME_24H) s_acfg.best = BEST_ALERT_ALLTIME_24H;
    s_acfg.lcd = Config::cfgGetBool("hc_al_lcd", true);
    s_acfg.web = Config::cfgGetBool("hc_al_web", true);
    s_acfg.hook = Config::cfgGetBool("hc_al_wh", false);
    s_acfg.hookBlock = Config::cfgGetBool("hc_al_whb", true);
    s_acfg.hookBest = Config::cfgGetBool("hc_al_whn", true);
    char *u = Config::cfgGetStrAlloc("hc_al_url", "");
    PThreadGuard g(s_alertMutex);
    free(s_hookUrl);
    s_hookUrl = u;
}

static AlertRec *alertBySeqLocked(uint32_t seq)
{
    if (!seq || seq > s_alertSeq || s_alertSeq - seq >= (uint32_t) ALERT_N) return nullptr;
    AlertRec &a = s_alerts[seq % ALERT_N];
    return a.seq == seq ? &a : nullptr;
}

static void pushAlertLocked(uint8_t type, int ch, int slot, const char *worker, double diff, double other,
                            uint32_t ts, uint32_t uptimeS)
{
    uint32_t seq = ++s_alertSeq;
    AlertRec &a = s_alerts[seq % ALERT_N];
    memset(&a, 0, sizeof(a));
    a.seq = seq;
    a.type = type;
    a.ch = (uint8_t) (ch < 0 ? 0 : ch);
    a.slot = (uint8_t) (slot < 0 ? 0xff : slot);
    a.diff = diff;
    a.other = other;
    a.ts = ts;
    a.uptimeS = uptimeS;
    snprintf(a.worker, sizeof(a.worker), "%s", worker ? worker : "");
    // v2.0.0-alpha.2: the coin is the live ticker of the connection at the moment of the alert
    snprintf(a.coin, sizeof(a.coin), "%s", coinTickerForChannel(a.ch));
}

void alertCheckNamed(int ch, int slot, const char *worker, double diff, double netDiff, double prevAll, double prev24,
                     uint32_t ts, uint32_t uptimeS)
{
    PThreadGuard g(s_alertMutex);
    int type = s_decider.decide(diff, netDiff, prevAll, prev24, ts != 0, ts, s_acfg.block, s_acfg.best);
    if (type == ALERT_NONE) return;
    double other = type == ALERT_POSSIBLE_BLOCK ? netDiff : type == ALERT_BEST_ALL ? prevAll : prev24;
    pushAlertLocked((uint8_t) type, ch, slot, worker, diff, other, ts, uptimeS);
    ESP_LOGW(TAG, "ALERT %s: share %.0f (%s %.0f)", type == ALERT_POSSIBLE_BLOCK ? "POSSIBLE BLOCK" : "NEW BEST", diff,
             type == ALERT_POSSIBLE_BLOCK ? "network" : "previous", other);
}

void alertTest()
{
    time_t now = 0;
    time(&now);
    PThreadGuard g(s_alertMutex);
    pushAlertLocked(ALERT_TEST, 0, s_chanSlot[0], "test", 0, 0, timeValidNow(now) ? (uint32_t) now : 0, upS());
}

bool alertSuppressStockOverlay() { return true; }

static const char *alertTypeName(int t)
{
    switch (t) {
    case ALERT_POSSIBLE_BLOCK: return "possible_block";
    case ALERT_BEST_ALL: return "best_all_time";
    case ALERT_BEST_24H: return "best_24h";
    case ALERT_TEST: return "test";
    default: return "none";
    }
}

static void fmtUptime(uint32_t s, char *out, size_t len)
{
    uint32_t d = s / 86400, h = (s % 86400) / 3600, m = (s % 3600) / 60;
    if (d) snprintf(out, len, "%lud %luh %lum", (unsigned long) d, (unsigned long) h, (unsigned long) m);
    else if (h) snprintf(out, len, "%luh %lum", (unsigned long) h, (unsigned long) m);
    else snprintf(out, len, "%lum", (unsigned long) m);
}

static void fmtClock(uint32_t ts, char *out, size_t len)
{
    if (!ts) { snprintf(out, len, "--:--"); return; }
    LocalTime lt = ukLocal(ts);
    snprintf(out, len, "%02d:%02d", lt.minuteOfDay / 60, lt.minuteOfDay % 60);
}

void alertsToJson(JsonObject obj, uint32_t sinceSeq)
{
    JsonObject c = obj["config"].to<JsonObject>();
    c["possibleBlock"] = s_acfg.block;
    c["newBest"] = s_acfg.best;
    c["lcd"] = s_acfg.lcd;
    c["web"] = s_acfg.web;
    c["webhook"] = s_acfg.hook;
    c["webhookBlock"] = s_acfg.hookBlock;
    c["webhookBest"] = s_acfg.hookBest;
    {
        PThreadGuard g(s_alertMutex);
        static const char *st[] = {"none", "skipped", "queued", "sent", "retrying", "failed"};
        JsonObject l = c["lastSend"].to<JsonObject>();
        l["state"] = st[s_hookLast.state < 6 ? s_hookLast.state : 0];
        l["type"] = alertTypeName(s_hookLast.type);
        l["attempts"] = s_hookLast.attempts;
        l["http"] = s_hookLast.http;
        l["reason"] = s_hookLast.reason;
        l["agoS"] = s_hookLast.state ? upS() - s_hookLast.uptimeS : 0;
    }
    {
        PThreadGuard g(s_alertMutex);
        // never send the webhook URL back in full (it contains the bot token / webhook secret)
        const char *u = s_hookUrl ? s_hookUrl : "";
        size_t n = strlen(u);
        char masked[48];
        if (n > 24) snprintf(masked, sizeof(masked), "%.20s...", u);
        else snprintf(masked, sizeof(masked), "%s", n ? "(set)" : "");
        c["webhookUrlMasked"] = masked;
        c["webhookUrlSet"] = n > 0;
        JsonArray arr = obj["alerts"].to<JsonArray>();
        uint32_t first = s_alertSeq >= (uint32_t) ALERT_N ? s_alertSeq - ALERT_N + 1 : 1;
        // "seq" = newest alert the client may consider delivered: an alert whose pool / worker
        // names are not resolved yet (service task, < 1 s) stops the list, so it is sent next poll
        uint32_t upto = s_alertSeq;
        for (uint32_t s = first; s <= s_alertSeq; s++) {
            AlertRec *a = alertBySeqLocked(s);
            if (a && !a->named) { upto = s - 1; break; }
            if (s <= sinceSeq || !a) continue;
            JsonObject o = arr.add<JsonObject>();
            o["seq"] = a->seq;
            o["type"] = alertTypeName(a->type);
            o["diff"] = a->diff;
            o["other"] = a->other;
            o["pool"] = a->slot == 0xff ? 0 : a->slot + 1;
            o["poolName"] = a->pool;
            o["worker"] = a->worker;
            o["ts"] = a->ts;
            o["uptimeS"] = a->uptimeS;
            o["coin"] = a->coin[0] ? a->coin : "?";
        }
        obj["seq"] = upto;
    }
    {
        // rc.2 (item 9) + v2.1: latched LCD alert + full details (share value, pool, time) for clickable modal
        uint32_t ls = 0;
        uint8_t lt = lcdAlertShown(&ls);
        obj["lcdAlert"] = alertTypeName(lt);
        obj["lcdAlertSeq"] = ls;
        if (lt != ALERT_NONE) {
            PThreadGuard g(s_alertMutex);
            AlertRec *la = ls ? alertBySeqLocked(ls) : nullptr;
            AlertRec rec{};
            bool have = false;
            if (la) { rec = *la; have = true; }
            else if (s_lcdLatchedRec.type == lt && s_lcdLatchedRec.diff > 0) { rec = s_lcdLatchedRec; have = true; }
            if (have) {
                JsonObject d = obj["lcdAlertDetail"].to<JsonObject>();
                d["type"] = alertTypeName(rec.type);
                d["diff"] = rec.diff;
                d["other"] = rec.other;
                d["pool"] = rec.slot == 0xff ? 0 : rec.slot + 1;
                d["poolName"] = rec.pool;
                d["worker"] = rec.worker;
                d["coin"] = rec.coin[0] ? rec.coin : "?";
                d["ts"] = rec.ts;
                d["uptimeS"] = rec.uptimeS;
            }
        }
    }
    time_t now = 0;
    time(&now);
    obj["now"] = timeValidNow(now) ? (uint32_t) now : 0;
}

bool alertsConfigFromJson(JsonObjectConst in)
{
    if (in["possibleBlock"].is<bool>()) Config::cfgSetBool("hc_al_pb", in["possibleBlock"].as<bool>());
    if (!in["newBest"].isNull()) Config::cfgSetU16("hc_al_nb", (uint16_t) clampInt(in["newBest"].as<int>(), 0, 2));
    if (in["lcd"].is<bool>()) Config::cfgSetBool("hc_al_lcd", in["lcd"].as<bool>());
    if (in["web"].is<bool>()) Config::cfgSetBool("hc_al_web", in["web"].as<bool>());
    if (in["webhook"].is<bool>()) Config::cfgSetBool("hc_al_wh", in["webhook"].as<bool>());
    if (in["webhookBlock"].is<bool>()) Config::cfgSetBool("hc_al_whb", in["webhookBlock"].as<bool>());
    if (in["webhookBest"].is<bool>()) Config::cfgSetBool("hc_al_whn", in["webhookBest"].as<bool>());
    if (in["webhookUrl"].is<const char *>()) {
        const char *u = in["webhookUrl"].as<const char *>();
        if (strlen(u) > 300) return false;
        if (u[0] && strncmp(u, "https://", 8) != 0 && strncmp(u, "http://", 7) != 0) return false;
        Config::cfgSetStr("hc_al_url", u);
    }
    alertLoad();
    return true;
}

bool alertLcdLatest(uint32_t afterSeq, AlertLcd &out)
{
    uint32_t seq = s_lcdSeq;
    if (!s_acfg.lcd || seq <= afterSeq) return false;
    PThreadGuard g(s_alertMutex);
    AlertRec *a = alertBySeqLocked(seq);
    if (!a) return false;
    // only alerts of the last 10 minutes (no stale popup after the LCD was rebuilt)
    if (upS() - a->uptimeS > 600) return false;
    memset(&out, 0, sizeof(out));
    out.seq = a->seq;
    out.type = a->type;
    out.diff = a->diff;
    out.other = a->other;
    snprintf(out.pool, sizeof(out.pool), "%s", a->pool);
    snprintf(out.worker, sizeof(out.worker), "%s", a->worker);
    snprintf(out.coin, sizeof(out.coin), "%s", a->coin[0] ? a->coin : "?");
    fmtClock(a->ts, out.clock, sizeof(out.clock));
    out.uptimeS = a->uptimeS;
    return true;
}

// rc.2 (item 9): latched LCD alert state, shared between the LVGL task and the web server
static volatile uint8_t s_lcdShown = ALERT_NONE;
static volatile uint32_t s_lcdShownSeq = 0;
static volatile bool s_lcdDismiss = false;

void lcdAlertSetShown(uint8_t type, uint32_t seq)
{
    if (type != ALERT_NONE && seq) {
        PThreadGuard g(s_alertMutex);
        AlertRec *a = alertBySeqLocked(seq);
        if (a) s_lcdLatchedRec = *a;
    } else if (type == ALERT_NONE) {
        PThreadGuard g(s_alertMutex);
        memset(&s_lcdLatchedRec, 0, sizeof(s_lcdLatchedRec));
    }
    s_lcdShownSeq = seq;
    s_lcdShown = type;
}

uint8_t lcdAlertShown(uint32_t *seq)
{
    if (seq) *seq = s_lcdShownSeq;
    return s_lcdShown;
}

void lcdAlertDismissRequest()
{
    s_lcdDismiss = true;
}

bool lcdAlertDismissTake()
{
    if (!s_lcdDismiss) return false;
    s_lcdDismiss = false;
    return true;
}

bool quietWakeOnBest() { return s_qWakeBest; }
bool quietWakeOnBlock() { return s_qcfg.wake; } // rc.4 (item 7)

bool alertLcdWake(uint8_t type)
{
    if (!s_quiet) return true;
    // quiet hours: only a possible block (or the test alert) turns the LCD on, if allowed
    if (type == ALERT_BEST_ALL && s_qWakeBest) return true; // rc.4 (item 7): opted-in new all-time best share
    return (type == ALERT_POSSIBLE_BLOCK || type == ALERT_TEST) && s_qcfg.wake;
}

static void jsonEscape(const char *in, char *out, size_t len)
{
    size_t o = 0;
    for (; *in && o + 2 < len; in++) {
        char c = *in;
        if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = c; }
        else if ((unsigned char) c < 0x20) out[o++] = ' ';
        else out[o++] = c;
    }
    out[o] = 0;
}

static bool hookSend(const char *text, int *httpOut, int *errOut)
{
    char *url = nullptr;
    {
        PThreadGuard g(s_alertMutex);
        if (s_hookUrl && s_hookUrl[0]) url = strdup(s_hookUrl);
    }
    if (!url) { *httpOut = 0; *errOut = -1; return false; }
    char *esc = (char *) heap_caps_malloc(400, MALLOC_CAP_SPIRAM);
    char *payload = (char *) heap_caps_malloc(768, MALLOC_CAP_SPIRAM);
    if (!esc || !payload) { free(esc); free(payload); free(url); *httpOut = 0; *errOut = ESP_ERR_NO_MEM; return false; }
    jsonEscape(text, esc, 400);
    // Telegram bot API (https://api.telegram.org/bot<token>/sendMessage?chat_id=<id>) uses "text",
    // Discord webhooks use "content"; other services (Slack, ntfy, ...) get both
    if (strstr(url, "api.telegram.org")) snprintf(payload, 768, "{\"text\":\"%s\"}", esc);
    else if (strstr(url, "discord")) snprintf(payload, 768, "{\"content\":\"%s\"}", esc);
    else snprintf(payload, 768, "{\"text\":\"%s\",\"content\":\"%s\"}", esc, esc);
    esp_http_client_config_t cfg = {};
    cfg.url = url;
    cfg.method = HTTP_METHOD_POST;
    cfg.timeout_ms = 8000;
    cfg.crt_bundle_attach = crt_bundle_attach;
    bool ok = false;
    int st = 0;
    esp_err_t err = ESP_FAIL;
    esp_http_client_handle_t cl = esp_http_client_init(&cfg);
    if (cl) {
        esp_http_client_set_header(cl, "Content-Type", "application/json");
        esp_http_client_set_post_field(cl, payload, strlen(payload));
        err = esp_http_client_perform(cl);
        st = esp_http_client_get_status_code(cl);
        esp_http_client_cleanup(cl);
        ok = hookDelivered(err == ESP_OK, st);
        if (!ok && !hookRetryable(err == ESP_OK, st)) st = -st; // marks "permanent" for the caller
    } else {
        err = ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "webhook: %s, HTTP %d%s", esp_err_to_name(err), st < 0 ? -st : st, ok ? "" : " (FAILED)");
    free(esc); free(payload); free(url);
    *httpOut = st;
    *errOut = (int) err;
    return ok;
}

// v2.0.0-alpha.3: sends with back-off retries (blocks first); the result is kept for the Alerts card
static void hookTask(void *)
{
    HookMsg *m = (HookMsg *) heap_caps_malloc(sizeof(HookMsg), MALLOC_CAP_SPIRAM);
    HookQueue<6> *pq = (HookQueue<6> *) heap_caps_calloc(1, sizeof(HookQueue<6>), MALLOC_CAP_SPIRAM);
    if (!m || !pq) { ESP_LOGE(TAG, "webhook task: no memory"); vTaskDelete(NULL); return; }
    HookJob job;
    for (;;) {
        uint32_t now = upS();
        // take everything that arrived
        while (xQueueReceive(s_hookQueue, m, 0) == pdTRUE) {
            if (!pq->push(m->text, m->type, now)) hookLastSet(HL_FAILED, m->type, 0, 0, 0, "send queue full, message dropped");
        }
        if (!pq->popDue(now, job)) {
            if (xQueueReceive(s_hookQueue, m, pdMS_TO_TICKS(1000)) == pdTRUE) pq->push(m->text, m->type, upS());
            continue;
        }
        int http = 0, err = 0;
        bool ok = hookSend(job.text, &http, &err);
        bool permanent = http < 0;
        if (http < 0) http = -http;
        if (ok) { hookLastSet(HL_SENT, job.type, job.attempts + 1, http, err, ""); continue; }
        char why[64];
        if (err == -1) snprintf(why, sizeof(why), "no webhook URL");
        else if (err != ESP_OK) snprintf(why, sizeof(why), "network/TLS error %s", esp_err_to_name(err));
        else snprintf(why, sizeof(why), "server answered HTTP %d", http);
        if (!permanent && err != -1 && pq->retry(job, upS())) {
            hookLastSet(HL_RETRYING, job.type, job.attempts, http, err, why);
        } else {
            hookLastSet(HL_FAILED, job.type, job.attempts + 1, http, err, why);
            ESP_LOGW(TAG, "webhook: giving up on a %s message (%s)", alertTypeName(job.type), why);
        }
    }
}

static void fmtDiff(double d, char *out, size_t len)
{
    static const char *u[] = {"", "k", "M", "G", "T", "P", "E"};
    int i = 0;
    while (d >= 1000 && i < 6) { d /= 1000; i++; }
    snprintf(out, len, d >= 100 ? "%.0f%s" : "%.1f%s", d, u[i]);
}

// service task: resolve names, publish to the LCD / web, send webhooks
static void alertService()
{
    char host[32] = "";
    for (;;) {
        AlertRec a;
        {
            PThreadGuard g(s_alertMutex);
            uint32_t next = s_lcdSeq + 1;
            if (next > s_alertSeq) break;
            AlertRec *p = alertBySeqLocked(next);
            if (!p) { s_lcdSeq = next; continue; } // overwritten
            a = *p;
        }
        if (a.slot != 0xff && a.slot < NUM_SLOTS) slotName(a.slot, a.pool, sizeof(a.pool));
        if (!a.coin[0] || a.coin[0] == '?') snprintf(a.coin, sizeof(a.coin), "%s", coinTickerForChannel(a.ch)); // keep the coin of the moment
        {
            PThreadGuard g(s_alertMutex);
            AlertRec *p = alertBySeqLocked(a.seq);
            if (p) { snprintf(p->pool, sizeof(p->pool), "%s", a.pool); snprintf(p->coin, sizeof(p->coin), "%s", a.coin); p->named = true; }
            s_lcdSeq = a.seq;
        }
        HookGate gate = hookGate(hookCfgNow(), a.type);
        if (gate != HG_SEND) {
            // never silent for a block: remember why nothing was sent
            if (a.type == ALERT_POSSIBLE_BLOCK || a.type == ALERT_TEST) {
                hookLastSet(HL_SKIPPED, a.type, 0, 0, 0, hookGateText(gate, a.type));
                ESP_LOGW(TAG, "alert %s: %s", alertTypeName(a.type), hookGateText(gate, a.type));
            }
            continue;
        }
        if (!s_hookQueue) {
            s_hookQueue = xQueueCreate(6, sizeof(HookMsg));
            if (!s_hookQueue || xTaskCreatePSRAM(hookTask, "hc_webhook", 8192, NULL, 2, NULL) != pdPASS) {
                ESP_LOGE(TAG, "webhook task not started");
                s_hookQueue = nullptr;
                hookLastSet(HL_FAILED, a.type, 0, 0, 0, "webhook task could not start (memory)");
                continue;
            }
        }
        if (!host[0]) {
            char *h = Config::getHostname();
            snprintf(host, sizeof(host), "%s", h ? h : "NerdQX");
            free(h);
        }
        static HookMsg m;
        char d1[16], d2[16], up[24];
        fmtDiff(a.diff, d1, sizeof(d1));
        fmtDiff(a.other, d2, sizeof(d2));
        fmtUptime(a.uptimeS, up, sizeof(up));
        formatHookText(m.text, sizeof(m.text), a.type, host, a.coin, d1, d2, a.pool, a.worker, up, HCUKOS_VERSION);
        m.type = a.type;
        if (xQueueSend(s_hookQueue, &m, 0) == pdTRUE) hookLastSet(HL_QUEUED, a.type, 0, 0, 0, "");
        else hookLastSet(HL_FAILED, a.type, 0, 0, 0, "send queue full");
    }
}

// ================================================================== memory / NVS budget
void memToJson(JsonObject obj)
{
    obj["internalFree"] = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    obj["internalMinFree"] = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    obj["internalLargest"] = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    obj["psramFree"] = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    obj["psramMinFree"] = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
    obj["psramTotal"] = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    obj["historyBytes"] = s_histBytes;
    nvs_stats_t st;
    if (nvs_get_stats(NULL, &st) == ESP_OK) {
        JsonObject n = obj["nvs"].to<JsonObject>();
        n["used"] = st.used_entries;
        n["free"] = st.free_entries;
        n["total"] = st.total_entries;
    }
    Config::storageToJson(obj["config"].to<JsonObject>()); // v2.0.0-alpha.3: settings store usage
    obj["hourlyPersistSkipped"] = s_hourlySkipped;
}

// ================================================================== backup
void backupToJson(JsonDocument &doc)
{
    time_t now = 0;
    time(&now);
    doc["hcukos"] = "settings-backup";
    doc["format"] = 1;
    doc["firmware"] = HCUKOS_NAME " " HCUKOS_VERSION;
    doc["created"] = timeValidNow(now) ? (uint32_t) now : 0;
    doc["note"] = "Contains WiFi, pool and alert settings incl. passwords - keep it private.";
    // v2 final (item 28b): the miner this backup came from (top level, outside "config": shown on restore,
    // never written by itself; the restore behaviour of the config keys is unchanged)
    {
        char *h = Config::getHostname();
        doc["hostname"] = h ? h : "";
        free(h);
    }
    Config::cfgExport(doc["config"].to<JsonObject>());
}

int restoreFromJson(JsonObjectConst cfg)
{
    int n = Config::cfgImport(cfg);
    alertLoad();
    quietLoad();
    return n;
}

// ================================================================== init / service
static bool sha256Impl(void *digest, const void *data, size_t len)
{
    mbedtls_sha256((const unsigned char *) data, len, (unsigned char *) digest, 0);
    return true;
}

void beta5Init()
{
    if (!b58_sha256_impl) b58_sha256_impl = sha256Impl;
    alertLoad();
    quietLoad();
    histInit();
}

void setChannelSlots(const volatile int *slots)
{
    for (int i = 0; i < NUM_SLOTS; i++) s_chanSlot[i] = slots[i] >= 0 && slots[i] < NUM_SLOTS ? slots[i] : i;
}

void beta5Service(int tick, const int *effPermilleBySlot)
{
    quietService();
    coinRefresh();
    alertService();
    if (tick % 2 == 0) histSample(effPermilleBySlot); // every 10 s
    if (s_hourlyDirty) hourlyFlush();
}

} // namespace hc
