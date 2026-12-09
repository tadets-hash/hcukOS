// hcukOS v2.0.0-alpha.1 - see hc_v2fw.h / hc_v2.h
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_v2fw.h"
#include "hc_v2.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "crt_bundle.h"
#include "global_state.h"
#include "hc_beta5.h"
#include "hc_coin.h"
#include "hc_config.h"
#include "hc_lcd.h"
#include "macros.h"
#include "nvs_config.h"
#include "utils.h"

static const char *TAG = "hcukos-v2";

namespace hc {

static inline uint32_t nowUnix()
{
    time_t t = 0;
    time(&t);
    return t >= 1700000000 ? (uint32_t) t : 0;
}
static inline uint32_t upSec() { return (uint32_t) (esp_timer_get_time() / 1000000LL); }

// ================================================================== settings (cached)
static char s_minerName[26] = "";
static int s_autoRebootH = 0;
static char *s_poolQr = nullptr; // guarded by s_cfgMutex
static bool s_lcdRotate = true;
static int s_lcdRotateSec = 10;
static char s_currency[4] = "GBP";
static pthread_mutex_t s_cfgMutex = PTHREAD_MUTEX_INITIALIZER;

static pthread_mutex_t s_priceMutex = PTHREAD_MUTEX_INITIALIZER;
static void setCurrency(const char *c)
{
    PThreadGuard g(s_priceMutex);
    if (c && (!strcmp(c, "GBP") || !strcmp(c, "USD") || !strcmp(c, "EUR"))) snprintf(s_currency, sizeof(s_currency), "%s", c);
}

static volatile bool s_cfgLoaded = false;
static void settingsLoad()
{
    s_cfgLoaded = true;
    char *n = Config::cfgGetStrAlloc("hc_mname", "");
    char clean[26];
    if (!sanitizeMinerName(n ? n : "", clean, sizeof(clean))) clean[0] = 0;
    free(n);
    char *q = Config::cfgGetStrAlloc("hc_qrurl", "");
    char *c = Config::cfgGetStrAlloc("hc_pcur", "GBP");
    setCurrency(c);
    PThreadGuard g(s_cfgMutex);
    snprintf(s_minerName, sizeof(s_minerName), "%s", clean);
    s_autoRebootH = clampAutoRebootHours(Config::cfgGetU16("hc_arbh", 0));
    free(s_poolQr);
    s_poolQr = q;
    s_lcdRotate = Config::cfgGetBool("hc_lrot", true);
    int sec = Config::cfgGetU16("hc_lrots", 10);
    s_lcdRotateSec = sec < 3 ? 3 : (sec > 600 ? 600 : sec);
    free(c);
}

const char *v2MinerName() { return s_minerName; }
int v2AutoRebootHours() { return s_autoRebootH; }
bool v2LcdRotate() { return s_lcdRotate; }
int v2LcdRotateSec() { return s_lcdRotateSec; }
static volatile uint32_t s_qrGen = 1;
uint32_t v2PoolQrGen() { return s_qrGen; }
void v2PoolQrCopy(char *buf, size_t len)
{
    PThreadGuard g(s_cfgMutex);
    snprintf(buf, len, "%s", s_poolQr ? s_poolQr : "");
}

char *v2UserWithName(char *user)
{
    if (!s_cfgLoaded) settingsLoad(); // the stratum configs are built before the hashchaser service starts
    if (!s_minerName[0] || !user || !user[0] || strchr(user, '.')) return user;
    size_t n = strlen(user) + strlen(s_minerName) + 2;
    char *out = (char *) malloc(n);
    if (!out) return user;
    applyMinerName(user, s_minerName, out, n);
    free(user);
    return out;
}

void v2SettingsToJson(JsonObject o)
{
    char *raw = Config::cfgGetStrAlloc("hc_mname", "");
    o["minerName"] = raw ? raw : "";
    free(raw);
    o["minerNameClean"] = s_minerName;
    char hn[40];
    o["hostnamePreview"] = sanitizeHostname(s_minerName, hn, sizeof(hn)) ? hn : "";
    char *h = Config::getHostname();
    o["hostname"] = h ? h : "";
    free(h);
    o["autoRebootHours"] = s_autoRebootH;
    o["autoRebootMax"] = AUTOREBOOT_MAX_H;
    {
        PThreadGuard g(s_cfgMutex);
        o["poolQrUrl"] = s_poolQr ? s_poolQr : "";
    }
    o["lcdRotate"] = s_lcdRotate;
    o["lcdRotateSec"] = s_lcdRotateSec;
    {
        PThreadGuard g(s_priceMutex);
        o["priceCurrency"] = s_currency;
    }
    o["uptimeS"] = upSec();
    o["paused"] = v2Paused();
    o["pauseInfo"] = v2PauseInfo();
}

bool v2SettingsFromJson(JsonObjectConst in, bool *restartRequired)
{
    // validate everything first: a rejected request changes nothing
    const char *name = in["minerName"].is<const char *>() ? in["minerName"].as<const char *>() : nullptr;
    if (name && strlen(name) > 24) return false;
    if (!in["autoRebootHours"].isNull()) {
        int h = in["autoRebootHours"].as<int>();
        if (h < 0 || h > AUTOREBOOT_MAX_H) return false;
    }
    const char *qr = in["poolQrUrl"].is<const char *>() ? in["poolQrUrl"].as<const char *>() : nullptr;
    if (qr) {
        if (strlen(qr) > 200) return false;
        for (const char *c = qr; *c; c++) if ((unsigned char) *c < 0x20) return false;
    }
    const char *cur = in["priceCurrency"].is<const char *>() ? in["priceCurrency"].as<const char *>() : nullptr;
    if (cur && strcmp(cur, "GBP") && strcmp(cur, "USD") && strcmp(cur, "EUR")) return false;

    if (name) {
        char clean[26];
        bool has = sanitizeMinerName(name, clean, sizeof(clean));
        if (strcmp(clean, s_minerName) && restartRequired) *restartRequired = true; // pool users change at reconnect
        Config::cfgSetStr("hc_mname", has ? clean : "");
        bool applyHost = in["applyHostname"].isNull() ? true : in["applyHostname"].as<bool>();
        if (has && applyHost) {
            char hn[40];
            if (sanitizeHostname(clean, hn, sizeof(hn))) {
                char *curHost = Config::getHostname();
                if (!curHost || strcmp(curHost, hn)) {
                    Config::setHostname(hn);
                    if (restartRequired) *restartRequired = true; // DHCP / mDNS name at the next boot
                }
                free(curHost);
            }
        }
    }
    if (!in["autoRebootHours"].isNull()) Config::cfgSetU16("hc_arbh", (uint16_t) in["autoRebootHours"].as<int>());
    if (qr) Config::cfgSetStr("hc_qrurl", qr);
    if (in["lcdRotate"].is<bool>()) Config::cfgSetBool("hc_lrot", in["lcdRotate"].as<bool>());
    if (!in["lcdRotateSec"].isNull()) Config::cfgSetU16("hc_lrots", (uint16_t) clampInt(in["lcdRotateSec"].as<int>(), 3, 600));
    if (cur) Config::cfgSetStr("hc_pcur", cur);
    settingsLoad();
    s_qrGen = s_qrGen + 1;
    return true;
}

// ================================================================== per-pool coinbase verification
static void vkey(char *k, size_t n, int slot, bool backup, const char *f)
{
    snprintf(k, n, backup ? "hc_b%d_%s" : "hc_s%d_%s", slot + 1, f);
}
uint16_t v2VerifyMode(int slot, bool backup)
{
    if (slot < 0 || slot >= NUM_SLOTS) return 0;
    if (!backup && slot < 2) return Config::getCoinbaseVerifyMode(slot);
    char k[16];
    vkey(k, sizeof(k), slot, backup, "cbv");
    uint16_t v = Config::cfgGetU16(k, 0);
    return v > 2 ? 0 : v;
}
uint16_t v2VerifyMaxFee(int slot, bool backup)
{
    if (slot < 0 || slot >= NUM_SLOTS) return 30;
    if (!backup && slot < 2) return Config::getCoinbaseMaxFee(slot);
    char k[16];
    vkey(k, sizeof(k), slot, backup, "cbf");
    return Config::cfgGetU16(k, 30);
}
bool v2VerifyForce(int slot, bool backup)
{
    if (slot < 0 || slot >= NUM_SLOTS) return false;
    if (!backup && slot < 2) return Config::getCoinbaseVerifyForce(slot);
    char k[16];
    vkey(k, sizeof(k), slot, backup, "cbx");
    return Config::cfgGetU16(k, 0) != 0;
}

// ================================================================== long history (raw flash A/B)
static pthread_mutex_t s_mutex = PTHREAD_MUTEX_INITIALIZER;
static Hist2 *s_h = nullptr;      // PSRAM
static Hist2 *s_copy = nullptr;   // PSRAM, flush copy (service task)
static uint32_t s_seq = 0;
static int s_nextCopy = 0;
static bool s_flashOk = false;
static volatile bool s_dirty = false;
static volatile bool s_forceFlush = false;
static volatile bool s_bestDirty = false;   // new all-time best: saved within 5 minutes
static volatile uint32_t s_flushDone = 0;
static int64_t s_lastFlushUs = 0;
static volatile uint32_t s_chTag[NUM_SLOTS] = {0};
static volatile uint8_t s_chSlot[NUM_SLOTS] = {0, 1, 2, 3, 4, 5};
static int64_t s_dayKey = -1;
static uint32_t s_dayHour = 0;
static double s_dayBest = 0;

struct PendingBlock { bool used; int ch; int slot; double diff, net; uint32_t ts, up; uint16_t worker; uint32_t tag; };
static PendingBlock s_pending[4];

static bool flashRead(uint32_t addr, void *dst, size_t len)
{
    return esp_flash_read(esp_flash_default_chip, dst, addr, len) == ESP_OK;
}

static void histLoad()
{
    uint32_t size = 0;
    esp_flash_get_size(esp_flash_default_chip, &size);
    if (size < HIST2_FLASH_END) {
        ESP_LOGW(TAG, "flash %u bytes: long history kept in RAM only", (unsigned) size);
        return;
    }
    s_flashOk = true;
    Hist2Hdr hdr[2] = {};
    bool valid[2] = {false, false};
    const uint32_t base[2] = {HIST2_FLASH_A, HIST2_FLASH_B};
    for (int i = 0; i < 2; i++) {
        if (!flashRead(base[i], &hdr[i], sizeof(Hist2Hdr))) continue;
        if (hdr[i].magic != HIST2_HDR_MAGIC || hdr[i].len != sizeof(Hist2)) continue;
        if (!flashRead(base[i] + sizeof(Hist2Hdr), s_copy, sizeof(Hist2))) continue;
        valid[i] = crc32(s_copy, sizeof(Hist2)) == hdr[i].crc && s_copy->valid();
    }
    int pick = hist2Pick(hdr, valid);
    if (pick < 0) {
        ESP_LOGI(TAG, "no long history in flash yet");
        return;
    }
    flashRead(base[pick] + sizeof(Hist2Hdr), s_h, sizeof(Hist2));
    if (!s_h->valid() || crc32(s_h, sizeof(Hist2)) != hdr[pick].crc) {
        s_h->reset();
        return;
    }
    s_seq = hdr[pick].seq;
    s_nextCopy = pick ^ 1;
    ESP_LOGI(TAG, "long history loaded (copy %c, seq %u, top %d, %u blocks)", pick ? 'B' : 'A',
             (unsigned) s_seq, s_h->topCount(), (unsigned) s_h->blockTotal);
}

void v2DoFlush()
{
    if (!s_h || !s_copy) return;
    {
        PThreadGuard g(s_mutex);
        memcpy(s_copy, s_h, sizeof(Hist2));
        s_dirty = false;
        s_forceFlush = false;
        s_bestDirty = false;
    }
    s_lastFlushUs = esp_timer_get_time();
    if (!s_flashOk) { s_flushDone = s_flushDone + 1; return; }
    Hist2Hdr h;
    h.magic = HIST2_HDR_MAGIC;
    h.seq = s_seq + 1;
    h.len = sizeof(Hist2);
    h.crc = crc32(s_copy, sizeof(Hist2));
    uint32_t base = s_nextCopy ? HIST2_FLASH_B : HIST2_FLASH_A;
    // header last: a power cut mid-write leaves this copy invalid and the other one is loaded
    bool ok = esp_flash_erase_region(esp_flash_default_chip, base, HIST2_FLASH_COPY) == ESP_OK &&
              esp_flash_write(esp_flash_default_chip, s_copy, base + sizeof(Hist2Hdr), sizeof(Hist2)) == ESP_OK &&
              esp_flash_write(esp_flash_default_chip, &h, base, sizeof(h)) == ESP_OK;
    if (ok) {
        // read back the header + crc of what was written
        Hist2Hdr r{};
        ok = flashRead(base, &r, sizeof(r)) && r.crc == h.crc && r.seq == h.seq;
    }
    if (ok) {
        s_seq = h.seq;
        s_nextCopy ^= 1;
        ESP_LOGI(TAG, "long history saved (copy %c, seq %u)", base == HIST2_FLASH_B ? 'B' : 'A', (unsigned) s_seq);
    } else {
        ESP_LOGE(TAG, "long history flash write failed (copy %c)", base == HIST2_FLASH_B ? 'B' : 'A');
        s_dirty = true;
    }
    s_flushDone = s_flushDone + 1;
}

void v2RequestFlush() { s_forceFlush = true; }
bool v2FlushPending() { return s_forceFlush || s_dirty; }

bool v2FlushAndWait(int timeoutMs)
{
    if (!s_h) return true;
    uint32_t before = s_flushDone;
    s_forceFlush = true;
    for (int t = 0; t < timeoutMs; t += 50) {
        if (s_flushDone != before) return true;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return false;
}

void v2Init()
{
    settingsLoad();
    s_h = (Hist2 *) heap_caps_calloc(1, sizeof(Hist2), MALLOC_CAP_SPIRAM);
    s_copy = (Hist2 *) heap_caps_calloc(1, sizeof(Hist2), MALLOC_CAP_SPIRAM);
    if (!s_h || !s_copy) {
        free(s_h); free(s_copy);
        s_h = s_copy = nullptr;
        ESP_LOGE(TAG, "no PSRAM for the long history - disabled");
        return;
    }
    s_h->reset();
    histLoad();
    s_lastFlushUs = esp_timer_get_time();
}

void v2Seed(const BestStore &b)
{
    if (!s_h) return;
    PThreadGuard g(s_mutex);
    bool any = s_h->topCount() > 0;
    for (int i = 0; i < DAYS_N && !any; i++) any = s_h->days[i].ts != 0;
    if (any) return;
    int n = 0;
    auto add = [&](const ShareRec &r) {
        if (!(r.diff > 0)) return;
        s_h->topRecord(r);
        if (r.ts) s_h->dayRecord(r.diff, r.ts, r.slot, (uint8_t) (r.rsv & 0xff), shareHost(r));
        n++;
    };
    add(b.allTime);
    for (int i = 0; i < BEST_TOP; i++) add(b.top[i]);
    for (int i = 0; i < BEST_HOURS; i++) add(b.hourly[i]);
    for (int i = 0; i < BEST_DAYS; i++) add(b.daily[i]);
    for (int i = 0; i < BEST_WEEKS; i++) add(b.weekly[i]);
    if (n) {
        s_dirty = true;
        ESP_LOGI(TAG, "long history seeded from %d stored best shares", n);
    }
}

uint32_t v2Tag(int ch) { return ch >= 0 && ch < NUM_SLOTS ? s_chTag[ch] : 0; }

void v2Share(int ch, int slot, double diff, double netDiff, uint32_t ts, uint16_t worker, uint32_t up)
{
    if (!s_h || !(diff > 0)) return;
    int c = ch >= 0 && ch < NUM_SLOTS ? ch : 0;
    uint32_t tag = s_chTag[c];
    bool block = isPossibleBlock(diff, netDiff);
    // cheap reject without the lock
    if (!block && diff <= s_h->top[TOP_N - 1].diff && ts && ts / 3600 == s_dayHour && diff <= s_dayBest) return;
    PThreadGuard g(s_mutex);
    uint8_t sl = (uint8_t) (slot >= 0 && slot < NUM_SLOTS ? slot : 0xff);
    if (ts >= 1700000000u) {
        if (ts / 3600 != s_dayHour) {
            // the UK day only changes on a whole hour: recompute the key once per hour
            s_dayHour = ts / 3600;
            int64_t k = ukDayKey(ts);
            if (k != s_dayKey) {
                s_dayKey = k;
                const DayRec &d = s_h->days[(size_t) (k % DAYS_N)];
                s_dayBest = (d.ts && ukDayKey(d.ts) == k) ? d.diff : 0;
            }
        }
        if (diff > s_dayBest) {
            if (s_h->dayRecord(diff, ts, sl, (uint8_t) (tag & 0xff), (uint8_t) ((tag >> 8) & 0xff))) s_dirty = true;
            s_dayBest = diff;
        }
    }
    if (diff > s_h->top[TOP_N - 1].diff) {
        ShareRec r{diff, ts, (uint8_t) c, sl, worker, up, tag};
        if (s_h->topRecord(r)) {
            s_dirty = true;
            if (s_h->top[0].diff == diff) s_bestDirty = true; // new all-time best: saved within 5 min
        }
    }
    if (block) {
        for (auto &p : s_pending) {
            if (p.used) continue;
            p = PendingBlock{true, c, slot, diff, netDiff, ts, up, worker, tag};
            break;
        }
    }
}

void v2Reset(bool includeAllTime)
{
    if (!s_h) return;
    PThreadGuard g(s_mutex);
    s_h->resetShares(!includeAllTime);
    s_dayBest = 0;
    s_dayKey = -1;
    s_dayHour = 0;
    s_dirty = true;
    s_forceFlush = true;
}

const char *v2HostName(uint8_t idx, char *buf, size_t len)
{
    if (!buf || !len) return "";
    buf[0] = 0;
    if (!s_h || !idx) return buf;
    PThreadGuard g(s_mutex);
    snprintf(buf, len, "%s", s_h->host(idx));
    return buf;
}

// ------------------------------------------------------------------ 30 days hourly
void v2HrPush(uint32_t hourTs, uint16_t gh, int16_t asic, int16_t vr)
{
    if (!s_h || !hourTs) return;
    PThreadGuard g(s_mutex);
    HrRec r{gh, asic, vr};
    if (s_h->hrPush(hourTs, r)) s_dirty = true;
}

int v2HrSnapshot(uint32_t from, uint32_t *ts, uint16_t *gh, int16_t *asic, int16_t *vr, int max)
{
    if (!s_h) return 0;
    PThreadGuard g(s_mutex);
    int n = 0;
    for (int i = 0; i < s_h->hrCount && n < max; i++) {
        uint32_t t = s_h->hrTsAt(i);
        const HrRec &r = s_h->hrAt(i);
        if (t < from || r.total == 0xffff) continue;
        ts[n] = t; gh[n] = r.total; asic[n] = r.asic; vr[n] = r.vr;
        n++;
    }
    return n;
}

bool v2HrTemps(uint32_t hourTs, float &asic, float &vr)
{
    if (!s_h) return false;
    PThreadGuard g(s_mutex);
    if (!s_h->hrCount || hourTs > s_h->hrLastHour) return false;
    uint32_t back = (s_h->hrLastHour - hourTs) / 3600;
    if ((s_h->hrLastHour - hourTs) % 3600 || back >= s_h->hrCount) return false;
    const HrRec &r = s_h->hrAt(s_h->hrCount - 1 - (int) back);
    if (r.asic == HR_GAP || r.vr == HR_GAP) return false;
    asic = r.asic / 10.0f;
    vr = r.vr / 10.0f;
    return true;
}

// ------------------------------------------------------------------ JSON
static void tagJson(JsonObject o, uint8_t coin1, uint8_t host)
{
    o["coin"] = coin1 ? coinTicker(coin1 - 1) : "?";
    o["host"] = (s_h && host) ? s_h->host(host) : "";
}

static void shareJson(const ShareRec &r, JsonObject o)
{
    o["diff"] = r.diff;
    o["ts"] = r.ts;
    o["pool"] = r.diff > 0 ? r.pool + 1 : 0;
    o["slot"] = (r.diff > 0 && r.slot != 0xff) ? r.slot + 1 : 0;
    o["uptimeS"] = r.uptime;
    o["workerIdx"] = r.worker;
    tagJson(o, (uint8_t) (r.rsv & 0xff), shareHost(r));
}

void v2BestToJson(JsonObject obj, uint32_t now)
{
    if (!s_h) { obj["error"] = "long history disabled (no PSRAM)"; return; }
    Hist2 *cp = (Hist2 *) heap_caps_malloc(sizeof(Hist2), MALLOC_CAP_SPIRAM);
    if (!cp) { obj["error"] = "no memory"; return; }
    {
        PThreadGuard g(s_mutex);
        memcpy(cp, s_h, sizeof(Hist2));
    }
    obj["flash"] = s_flashOk;
    obj["seq"] = s_seq;
    // windows in calendar days (Europe/London) - 24 h and All Time come from the precise rings
    static const int days[] = {7, 30, 60, 90, 120, 150, 180, 210, 240, 270, 300, 330, 365};
    JsonArray w = obj["days"].to<JsonArray>();
    for (int d : days) {
        DayRec r = cp->bestDays(now, d);
        JsonObject o = w.add<JsonObject>();
        o["days"] = d;
        o["diff"] = r.diff;
        o["ts"] = r.ts;
        o["slot"] = (r.diff > 0 && r.slot != 0xff) ? r.slot + 1 : 0;
        tagJson(o, r.coin, r.host);
    }
    // how far back the daily record goes (cards beyond it are "still filling")
    uint32_t oldest = 0;
    for (int i = 0; i < DAYS_N; i++)
        if (cp->days[i].ts && (!oldest || cp->days[i].ts < oldest)) oldest = cp->days[i].ts;
    obj["oldestDay"] = oldest;
    JsonArray top = obj["top"].to<JsonArray>();
    for (int i = 0; i < TOP_N && cp->top[i].diff > 0; i++) shareJson(cp->top[i], top.add<JsonObject>());
    // (the 31-day table / chart use the tagged NVS daily ring of /best; not repeated here: response size)
    JsonArray bl = obj["blocks"].to<JsonArray>();
    for (int i = 0; i < cp->blockCount(); i++) {
        const BlockRec &b = cp->blockAt(i);
        JsonObject o = bl.add<JsonObject>();
        o["diff"] = b.diff;
        o["netDiff"] = b.netDiff;
        o["ts"] = b.ts;
        o["height"] = b.height;
        o["rewardSat"] = b.rewardSat;
        o["unitsPerCoin"] = coinUnitsPerCoin(b.coin ? b.coin - 1 : COIN_BTC);
        o["uptimeS"] = b.uptime;
        o["slot"] = b.slot != 0xff ? b.slot + 1 : 0;
        o["workerIdx"] = b.worker;
        tagJson(o, b.coin, b.host);
    }
    obj["blockTotal"] = cp->blockTotal;
    free(cp);
}

// ================================================================== pause hashing
static volatile bool s_paused = false;
static char s_pauseInfo[40] = "";
static int64_t s_pauseSinceUs = 0;

bool v2Paused() { return s_paused; }
const char *v2PauseInfo() { return s_pauseInfo; }

void v2PauseEvaluate(bool pauseActive, const char *name, int endMin)
{
    if (pauseActive && !s_paused) {
        if (POWER_MANAGEMENT_MODULE.isShutdown()) return; // already stopped by something else (overheat, power off)
        snprintf(s_pauseInfo, sizeof(s_pauseInfo), "%.20s until %02d:%02d", name && name[0] ? name : "pause",
                 (endMin / 60) % 24, endMin % 60);
        ESP_LOGW(TAG, "pause schedule '%s': stopping the ASICs (web UI and LCD stay on)", name ? name : "");
        s_paused = true;
        s_pauseSinceUs = esp_timer_get_time();
        POWER_MANAGEMENT_MODULE.shutdown();
        return;
    }
    if (!pauseActive && s_paused) {
        // the ASIC power-up sequence only runs at boot: resume with a clean restart (settings and
        // history are flushed first). Never sooner than 60 s after the pause began (boot-loop guard).
        if (esp_timer_get_time() - s_pauseSinceUs < 60LL * 1000000LL) return;
        ESP_LOGW(TAG, "pause schedule over: restarting to resume hashing");
        v2DoFlush();
        Config::flushAndWait(2000);
        POWER_MANAGEMENT_MODULE.restart();
    }
}

// ================================================================== coin price (LCD screen 2)
static volatile int s_mainCh = 0;
static char s_priceTicker[8] = "";
static char s_priceCur[4] = "";
static double s_price = 0;
static int64_t s_priceUs = 0;
static bool s_priceUnsupported = false;
static bool s_priceTask = false;

void v2SetMainChannel(int ch) { if (ch >= 0 && ch < NUM_SLOTS) s_mainCh = ch; }

void v2CoinInfo(V2Coin &out)
{
    memset(&out, 0, sizeof(out));
    int ch = s_mainCh;
    out.ch = ch;
    snprintf(out.ticker, sizeof(out.ticker), "%s", coinTickerForChannel(ch));
    uint32_t h = 0;
    if (templateBlockInfo(ch, &h, nullptr)) out.height = h;
    PThreadGuard g(s_priceMutex);
    snprintf(out.currency, sizeof(out.currency), "%s", s_currency);
    out.supported = true;
    if (!strcmp(s_priceTicker, out.ticker) && !strcmp(s_priceCur, s_currency)) {
        out.supported = !s_priceUnsupported;
        out.price = s_priceUnsupported ? 0 : s_price;
        out.ageS = s_priceUs ? (uint32_t) ((esp_timer_get_time() - s_priceUs) / 1000000LL) : 0;
    }
}

// Coinbase public spot price (no account, no key): https://api.coinbase.com/v2/prices/BTC-GBP/spot
static int fetchPrice(const char *ticker, const char *cur, double &price)
{
    char url[96];
    snprintf(url, sizeof(url), "https://api.coinbase.com/v2/prices/%s-%s/spot", ticker, cur);
    esp_http_client_config_t cfg = {};
    cfg.url = url;
    cfg.method = HTTP_METHOD_GET;
    cfg.timeout_ms = 8000;
    cfg.crt_bundle_attach = crt_bundle_attach;
    cfg.buffer_size = 1024;
    esp_http_client_handle_t cl = esp_http_client_init(&cfg);
    if (!cl) return -1;
    int status = -1;
    if (esp_http_client_open(cl, 0) == ESP_OK) {
        esp_http_client_fetch_headers(cl);
        status = esp_http_client_get_status_code(cl);
        char body[384];
        int n = 0, r;
        while (n < (int) sizeof(body) - 1 && (r = esp_http_client_read(cl, body + n, sizeof(body) - 1 - n)) > 0) n += r;
        body[n] = 0;
        if (status == 200) {
            JsonDocument doc;
            if (deserializeJson(doc, body) == DeserializationError::Ok) {
                const char *a = doc["data"]["amount"] | (const char *) nullptr;
                price = a ? strtod(a, nullptr) : 0;
                if (!(price > 0)) status = -2;
            } else {
                status = -2;
            }
        }
    }
    esp_http_client_cleanup(cl);
    return status;
}

static void priceTask(void *)
{
    for (;;) {
        char ticker[8], cur[4];
        snprintf(ticker, sizeof(ticker), "%s", coinTickerForChannel(s_mainCh));
        {
            PThreadGuard g(s_priceMutex);
            snprintf(cur, sizeof(cur), "%s", s_currency);
        }
        int waitS = 300;
        if (ticker[0] == '?' || !ticker[0]) {
            waitS = 30; // coin not detected yet
        } else {
            double p = 0;
            int st = fetchPrice(ticker, cur, p);
            PThreadGuard g(s_priceMutex);
            bool same = !strcmp(s_priceTicker, ticker) && !strcmp(s_priceCur, cur);
            snprintf(s_priceTicker, sizeof(s_priceTicker), "%s", ticker);
            snprintf(s_priceCur, sizeof(s_priceCur), "%s", cur);
            if (st == 200) {
                s_price = p; s_priceUs = esp_timer_get_time(); s_priceUnsupported = false;
            } else if (st == 404 || st == 400) {
                s_price = 0; s_priceUnsupported = true; waitS = 6 * 3600; // Coinbase does not list it
            } else {
                if (!same) { s_price = 0; s_priceUs = 0; }
                s_priceUnsupported = false;
                waitS = 120; // offline / timeout: keep the last price, retry gently
            }
            ESP_LOGI(TAG, "price %s-%s: HTTP %d", ticker, cur, st);
        }
        // wake early when the coin of the main connection changes
        for (int t = 0; t < waitS; t += 5) {
            vTaskDelay(pdMS_TO_TICKS(5000));
            if (strcmp(ticker, coinTickerForChannel(s_mainCh))) break;
        }
    }
}

// ================================================================== simulated block
void v2SimulateBlock()
{
    // same call as a real share at the network difficulty (bestRecord -> alertCheckNamed): only the
    // history / block log is skipped, so the LCD, web and webhook paths are the real ones
    double net = 1e6;
    uint32_t ts = nowUnix();
    alertCheckNamed(0, -1, "simulated", net * 1.01, net, net * 100, net * 100, ts, upSec());
}

// ================================================================== service
static void refreshTags()
{
    if (!s_h || !STRATUM_MANAGER) return;
    static char host[64];
    for (int ch = 0; ch < NUM_SLOTS; ch++) {
        host[0] = 0;
        STRATUM_MANAGER->copyHost(ch, host, sizeof(host));
        uint8_t hidx = 0;
        if (host[0]) {
            bool changed = false;
            uint8_t pinned[NUM_SLOTS];
            for (int i = 0; i < NUM_SLOTS; i++) pinned[i] = (uint8_t) ((s_chTag[i] >> 8) & 0xff);
            PThreadGuard g(s_mutex);
            hidx = s_h->hostIntern(host, pinned, NUM_SLOTS, &changed);
            if (changed) s_dirty = true;
        }
        uint8_t coin = coinIdForChannel(ch);
        s_chTag[ch] = coin == COIN_UNKNOWN ? ((uint32_t) hidx << 8) : shareTag(coin, hidx);
    }
}

static void processPending()
{
    PendingBlock pend[4];
    {
        PThreadGuard g(s_mutex);
        memcpy(pend, s_pending, sizeof(pend));
        for (auto &p : s_pending) p.used = false;
    }
    for (auto &p : pend) {
        if (!p.used) continue;
        BlockRec b{};
        b.diff = p.diff;
        b.netDiff = p.net;
        b.ts = p.ts;
        b.uptime = p.up;
        b.worker = p.worker;
        b.slot = (uint8_t) (p.slot >= 0 && p.slot < NUM_SLOTS ? p.slot : 0xff);
        b.ch = (uint8_t) p.ch;
        b.coin = (uint8_t) (p.tag & 0xff);
        b.host = (uint8_t) ((p.tag >> 8) & 0xff);
        uint32_t h = 0;
        uint64_t sat = 0;
        if (templateBlockInfo(p.ch, &h, &sat)) {
            b.height = h;
            b.rewardSat = sat;
        }
        {
            PThreadGuard g(s_mutex);
            s_h->blockAdd(b);
        }
        ESP_LOGW(TAG, "POSSIBLE BLOCK logged: share %.0f >= network %.0f, height %u", b.diff, b.netDiff, (unsigned) b.height);
        s_dirty = true;
        s_forceFlush = true;
    }
}

void v2Service(int tick)
{
    if (tick % 2 == 0) refreshTags();
    if (s_h) processPending();
    if (!s_priceTask && tick > 6 && lcdScreensEnabled()) {
        s_priceTask = true;
        if (xTaskCreatePSRAM(priceTask, "hc_price", 8192, NULL, 2, NULL) != pdPASS) ESP_LOGE(TAG, "price task not started");
    }
    int64_t now = esp_timer_get_time();
    int64_t since = now - s_lastFlushUs;
    if (s_h && (s_forceFlush || (s_bestDirty && since > 5LL * 60LL * 1000000LL) ||
                (s_dirty && since > 30LL * 60LL * 1000000LL)))
        v2DoFlush();
}

} // namespace hc
