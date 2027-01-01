// hcukOS v2.1.0-rc9 - Block-Found Auto Pool Switch (per split slot, OFF by default)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_bfswitch.h"

#include <string>
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ArduinoJson.h"
#include "psram_allocator.h"
#include "nvs_config.h"
#include "hc_config.h"
#include "hc_service.h"

extern "C" bool hcProbeTcpGlobal(const char *host, int port);
static const char *TAG = "hc-bfswitch";

namespace hc {
namespace bf {

static const long GRACE_S = 30 * 60;        // a block not seen on chain for 30 min while its height is taken = orphaned
static const long GIVE_UP_S = 24 * 3600;    // never verified within 24 h: stay put
static const int CHECK_EVERY_S = 60;
static const int LOG_N = 12;

struct Pending {
    bool used = false;
    int slot = -1;
    char hash[65] = {0};
    uint32_t height = 0;
    char coin[8] = {0};
    char host[80] = {0};
    int port = 0;
    int64_t foundUs = 0;
    int64_t lastCheckUs = 0;
    bool poolSeen = false;
    char lastWhy[96] = {0};
};

struct LogEnt { uint32_t ts; uint8_t slot; char text[120]; };

static Pending s_pend[NUM_SLOTS];
static LogEnt s_log[LOG_N];
static int s_logHead = 0, s_logCount = 0;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task = nullptr;
static char s_status[NUM_SLOTS][120];

static void key(char *k, size_t n, int slot, const char *f) { snprintf(k, n, "hc_bf%d_%s", slot + 1, f); }

bool enabled(int slot)
{
    if (slot < 0 || slot >= NUM_SLOTS) return false;
    char k[20]; key(k, sizeof(k), slot, "en");
    return Config::cfgGetU16(k, 0) != 0;
}
int confirmationsNeeded(int slot)
{
    if (slot < 0 || slot >= NUM_SLOTS) return 1;
    char k[20]; key(k, sizeof(k), slot, "cf");
    return clampConfs(Config::cfgGetU16(k, 1));
}
bool swapped(int slot)
{
    if (slot < 0 || slot >= NUM_SLOTS) return false;
    char k[20]; key(k, sizeof(k), slot, "sw");
    return Config::cfgGetU16(k, 0) != 0;
}
static void setSwapped(int slot, bool sw)
{
    char k[20]; key(k, sizeof(k), slot, "sw");
    Config::cfgSetU16(k, sw ? 1 : 0);
}

void logEvent(int slot, const char *text)
{
    time_t now = 0; time(&now);
    portENTER_CRITICAL(&s_mux);
    LogEnt &e = s_log[s_logHead];
    e.ts = (uint32_t) now;
    e.slot = (uint8_t) slot;
    snprintf(e.text, sizeof(e.text), "%s", text ? text : "");
    s_logHead = (s_logHead + 1) % LOG_N;
    if (s_logCount < LOG_N) s_logCount++;
    if (slot >= 0 && slot < NUM_SLOTS) snprintf(s_status[slot], sizeof(s_status[slot]), "%s", text ? text : "");
    portEXIT_CRITICAL(&s_mux);
    ESP_LOGW(TAG, "pool %d: %s", slot + 1, text ? text : "");
}

// ---------------------------------------------------------------- HTTP GET (bounded)
struct Resp { char *buf; int len; int cap; };
static esp_err_t onHttp(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->user_data) {
        Resp *r = (Resp *) evt->user_data;
        int n = evt->data_len;
        if (n > r->cap - 1 - r->len) n = r->cap - 1 - r->len;
        if (n > 0) { memcpy(r->buf + r->len, evt->data, n); r->len += n; r->buf[r->len] = 0; }
    }
    return ESP_OK;
}

// returns HTTP status (0 = connection failed / timeout). Redirects are not followed.
static int httpGet(const char *url, char *buf, int cap)
{
    Resp r{buf, 0, cap};
    buf[0] = 0;
    esp_http_client_config_t cfg = {};
    cfg.url = url;
    cfg.event_handler = onHttp;
    cfg.user_data = &r;
    cfg.timeout_ms = 8000;
    cfg.disable_auto_redirect = true;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return 0;
    esp_err_t err = esp_http_client_perform(c);
    int st = err == ESP_OK ? esp_http_client_get_status_code(c) : 0;
    esp_http_client_cleanup(c);
    return st;
}

static char *bigBuf(int cap)
{
    char *b = (char *) heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!b) b = (char *) malloc(cap);
    return b;
}

// ---------------------------------------------------------------- pool signal (hcukPOOL on the LAN)
// true if the pool's read-only LAN summary reports a block at this height. The on-chain
// confirmation check of the exact block hash below still decides.
static bool poolListsBlock(const Pending &p, char *why, size_t wl)
{
    int wp = hcukPoolSummaryPort(p.host, p.port);
    if (!wp) { snprintf(why, wl, "not an hcukPOOL LAN endpoint"); return false; }
    char url[200];
    snprintf(url, sizeof(url), "http://%s:%d/api/cyd-summary", p.host, wp);
    const int cap = 32768; // summary includes every connected miner
    char *buf = bigBuf(cap);
    if (!buf) return false;
    int st = httpGet(url, buf, cap);
    bool found = false;
    if (st == 200) {
        PSRAMAllocator al;
        JsonDocument doc(&al);
        JsonDocument filter(&al);
        filter["schema"] = true;
        filter["ticker"] = true;
        filter["pool"]["blocks_found"] = true;
        filter["pool"]["last_block"] = true;
        if (!deserializeJson(doc, buf, DeserializationOption::Filter(filter)))
            found = summaryReportsBlock(doc.as<JsonVariantConst>(), wp, p.coin, p.height);
        snprintf(why, wl, found ? "pool reports the block" : "pool does not report the block (yet)");
    } else if (st >= 300 && st < 400) {
        snprintf(why, wl, "pool API needs a login (HTTP %d)", st);
    } else {
        snprintf(why, wl, "pool API not reachable (HTTP %d)", st);
    }
    free(buf);
    return found;
}

// ---------------------------------------------------------------- explorer check
static long parseLong(const char *s) { return s ? strtol(s, nullptr, 10) : 0; }

static ExplorerBlock checkExplorer(const Pending &p, char *why, size_t wl)
{
    ExplorerBlock b;
    const char *base = explorerFor(p.coin);
    if (!base[0]) { snprintf(why, wl, "no public explorer known for coin %s", p.coin[0] ? p.coin : "?"); return b; }
    const int cap = 6000;
    char *buf = bigBuf(cap);
    if (!buf) { snprintf(why, wl, "out of memory"); return b; }
    char url[160];
    bool bch = !strcasecmp(p.coin, "BCH");
    snprintf(url, sizeof(url), "%s/api/blocks/tip/height", base);
    int st = httpGet(url, buf, cap);
    if (st == 200) b.tip = parseLong(buf);
    if (b.tip <= 0) { snprintf(why, wl, "%s tip height unavailable (HTTP %d)", base, st); free(buf); return b; }

    PSRAMAllocator al;
    if (!bch) {
        snprintf(url, sizeof(url), "%s/api/block/%s/status", base, p.hash);
        st = httpGet(url, buf, cap);
        if (st == 200) {
            JsonDocument doc(&al);
            if (!deserializeJson(doc, buf)) {
                b.reached = true;
                b.inBest = doc["in_best_chain"] | false;
                b.found = b.inBest || !doc["height"].isNull();
                b.height = doc["height"] | 0L;
                b.stale = b.found && !b.inBest;
            }
        }
    } else {
        snprintf(url, sizeof(url), "%s/api/block/%s", base, p.hash);
        st = httpGet(url, buf, cap);
        if (st == 200) {
            JsonDocument doc(&al);
            if (!deserializeJson(doc, buf)) {
                b.reached = true;
                b.found = true;
                b.height = doc["height"] | 0L;
                b.stale = doc["stale"] | false;
                b.inBest = !b.stale;
            }
        } else if (st >= 400) {
            b.reached = true; // explorer answered: it does not know this hash
            b.found = false;
        }
    }
    if (!b.reached) { snprintf(why, wl, "%s block lookup failed (HTTP %d)", base, st); free(buf); return b; }
    if (b.found && bch && b.inBest && b.height > 0) {
        // make sure the canonical chain has our hash at that height
        snprintf(url, sizeof(url), "%s/api/block-height/%ld", base, b.height);
        if (httpGet(url, buf, cap) == 200) {
            char canon[80]; snprintf(canon, sizeof(canon), "%s", buf);
            for (char *c = canon; *c; c++) if (*c == '\n' || *c == '\r' || *c == ' ') { *c = 0; break; }
            if (validHash(canon) && strcasecmp(canon, p.hash) != 0) { b.inBest = false; b.stale = true; }
        }
    }
    if (!b.found && p.height > 0 && b.tip >= (long) p.height) {
        snprintf(url, sizeof(url), "%s/api/block-height/%lu", base, (unsigned long) p.height);
        if (httpGet(url, buf, cap) == 200 && validHash(buf)) b.heightTaken = strcasecmp(buf, p.hash) != 0;
    }
    if (!b.found) snprintf(why, wl, "block not on chain yet (%s)", base);
    else if (!b.inBest) snprintf(why, wl, "block not in the best chain (%s)", base);
    else snprintf(why, wl, "%ld confirmation(s) (%s)", confirmations(b), base);
    free(buf);
    return b;
}

// ---------------------------------------------------------------- candidate from the ASIC result task
void onWinningBlock(int ch, int slot, const char *coin, const char *host, int port, uint32_t height, const uint8_t hashBe[32])
{
    if (slot < 0 || slot >= NUM_SLOTS || !enabled(slot)) return;
    char hex[65];
    for (int k = 0; k < 32; k++) snprintf(hex + 2 * k, 3, "%02x", hashBe[k]);
    // Load settings before entering the spinlock: loading takes locks and allocates memory.
    char curHost[80];
    int curPort;
    {
        hc::SlotCfg sc;
        if (bf::swapped(slot)) hc::loadBackup(slot, sc); else hc::loadSlot(slot, sc);
        snprintf(curHost, sizeof(curHost), "%s", sc.host ? sc.host : "");
        curPort = sc.port;
        hc::freeSlot(sc);
    }
    portENTER_CRITICAL(&s_mux);
    Pending &p = s_pend[slot];
    bool dup = p.used && !strcmp(p.hash, hex);
    if (!dup) {
        p = Pending{};
        p.used = true;
        p.slot = slot;
        snprintf(p.hash, sizeof(p.hash), "%s", hex);
        p.height = height;
        snprintf(p.coin, sizeof(p.coin), "%s", coin ? coin : "");
        snprintf(p.host, sizeof(p.host), "%s", curHost);
        p.port = curPort;
        (void) host; (void) port;
        p.foundUs = esp_timer_get_time();
    }
    portEXIT_CRITICAL(&s_mux);
    if (!dup) {
        char t[240];
        snprintf(t, sizeof(t), "block candidate %.16s... at height %lu: waiting for %d on-chain confirmation(s)", hex,
                 (unsigned long) height, confirmationsNeeded(slot));
        logEvent(slot, t);
    }
    (void) ch;
}

// implemented in stratum_manager_hc.cpp: endpoint that would become main after a swap, and swap
bool bfOtherEndpoint(int slot, char *host, size_t hl, int *port, bool *configured);
void bfApplySwap(int slot);

static void process(Pending &p)
{
    int slot = p.slot;
    long ageS = (long) ((esp_timer_get_time() - p.foundUs) / 1000000LL);
    if (!enabled(slot)) {
        logEvent(slot, "auto pool switch was turned off while waiting: no switch");
        p.used = false;
        return;
    }
    char why[96];
    if (!p.poolSeen && poolListsBlock(p, why, sizeof(why))) {
        p.poolSeen = true;
        char t[240]; snprintf(t, sizeof(t), "pool reports a block found at this height (checking %.16s...)", p.hash);
        logEvent(slot, t);
    }
    ExplorerBlock b = checkExplorer(p, why, sizeof(why));
    int need = confirmationsNeeded(slot);
    Verdict v = decide(b, need, ageS, GRACE_S, GIVE_UP_S);
    char t[240];
    switch (v) {
    case V_CONFIRMED: {
        char host[80] = {0}; int port = 0; bool configured = false;
        bool known = bfOtherEndpoint(slot, host, sizeof(host), &port, &configured);
        if (!known || !configured) {
            snprintf(t, sizeof(t), "block %.16s... confirmed (%ld) but pool %d has no backup: no switch", p.hash, confirmations(b), slot + 1);
            logEvent(slot, t);
            p.used = false;
            return;
        }
        if (!hcProbeTcpGlobal(host, port)) {
            snprintf(t, sizeof(t), "block %.16s... confirmed (%ld) but the other pool %s:%d is down: staying put, will retry", p.hash,
                     confirmations(b), host, port);
            logEvent(slot, t);
            return; // retry next round
        }
        bool wasSwapped = swapped(slot);
        setSwapped(slot, !wasSwapped);
        Config::flushAndWait(2000);
        bfApplySwap(slot);
        snprintf(t, sizeof(t), "block %.16s... confirmed on-chain (%ld confirmation(s)): main and backup swapped%s", p.hash,
                 confirmations(b), wasSwapped ? " back" : "");
        logEvent(slot, t);
        p.used = false;
        return;
    }
    case V_ORPHANED:
        snprintf(t, sizeof(t), "block %.16s... orphaned / not accepted on chain: no switch", p.hash);
        logEvent(slot, t);
        p.used = false;
        return;
    case V_GAVE_UP:
        snprintf(t, sizeof(t), "block %.16s... could not be verified within 24 h (%s): no switch", p.hash, why);
        logEvent(slot, t);
        p.used = false;
        return;
    default:
        if (strcmp(p.lastWhy, why) != 0) {
            snprintf(p.lastWhy, sizeof(p.lastWhy), "%s", why);
            snprintf(t, sizeof(t), "block %.16s... waiting: %s (need %d confirmation(s)); no switch until verified", p.hash, why, need);
            logEvent(slot, t);
        }
        return;
    }
}

static void task(void *)
{
    for (;;) {
        for (int s = 0; s < NUM_SLOTS; s++) {
            Pending copy;
            bool run = false;
            portENTER_CRITICAL(&s_mux);
            if (s_pend[s].used) {
                int64_t now = esp_timer_get_time();
                if (now - s_pend[s].lastCheckUs >= (int64_t) CHECK_EVERY_S * 1000000LL || s_pend[s].lastCheckUs == 0) {
                    s_pend[s].lastCheckUs = now ? now : 1;
                    copy = s_pend[s];
                    run = true;
                }
            }
            portEXIT_CRITICAL(&s_mux);
            if (!run) continue;
            process(copy);
            portENTER_CRITICAL(&s_mux);
            // keep the result unless a newer candidate replaced it meanwhile
            if (s_pend[s].used && !strcmp(s_pend[s].hash, copy.hash)) {
                bool keep = copy.used;
                int64_t lc = s_pend[s].lastCheckUs;
                s_pend[s] = copy;
                s_pend[s].lastCheckUs = lc;
                s_pend[s].used = keep;
            }
            portEXIT_CRITICAL(&s_mux);
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

void start()
{
    if (s_task) return;
    xTaskCreate(task, "hc_bfswitch", 10240, nullptr, 2, &s_task);
}

void toJson(JsonObject o)
{
    JsonArray slots = o["slots"].to<JsonArray>();
    for (int s = 0; s < NUM_SLOTS; s++) {
        JsonObject e = slots.add<JsonObject>();
        e["slot"] = s + 1;
        e["enabled"] = enabled(s);
        e["confirmations"] = confirmationsNeeded(s);
        e["swapped"] = swapped(s);
        portENTER_CRITICAL(&s_mux);
        e["pending"] = s_pend[s].used;
        char st[120]; snprintf(st, sizeof(st), "%s", s_status[s]);
        portEXIT_CRITICAL(&s_mux);
        e["status"] = st;
    }
    JsonArray lg = o["log"].to<JsonArray>();
    portENTER_CRITICAL(&s_mux);
    int count = s_logCount, head = s_logHead;
    portEXIT_CRITICAL(&s_mux);
    // Copy each entry out of the spinlock before building JSON (JSON building allocates).
    for (int i = 0; i < count; i++) {
        int idx = (head - 1 - i + LOG_N * 2) % LOG_N;
        portENTER_CRITICAL(&s_mux);
        LogEnt l = s_log[idx];
        portEXIT_CRITICAL(&s_mux);
        JsonObject e = lg.add<JsonObject>();
        e["ts"] = l.ts;
        e["slot"] = l.slot + 1;
        e["text"] = std::string(l.text);
    }
}

bool fromJson(JsonObjectConst o)
{
    JsonArrayConst in = o["slots"].as<JsonArrayConst>();
    if (in.isNull()) return false;
    for (JsonObjectConst e : in) {
        int s = (e["slot"] | 0) - 1;
        if (s < 0 || s >= NUM_SLOTS) return false;
        char k[20];
        if (e["enabled"].is<bool>()) { key(k, sizeof(k), s, "en"); Config::cfgSetU16(k, e["enabled"].as<bool>() ? 1 : 0); }
        if (!e["confirmations"].isNull()) { key(k, sizeof(k), s, "cf"); Config::cfgSetU16(k, (uint16_t) clampConfs(e["confirmations"].as<int>())); }
    }
    return true;
}

} // namespace bf
} // namespace hc
