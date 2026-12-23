// hcukOS beta4 - LCD runtime state (see hc_lcd.h)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_lcd.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include "hc_guard.h"
#include "nvs.h"
#include "nvs_config.h"

static const char *TAG = "hc_lcd";

namespace hc {

static volatile int64_t s_miningStartUs = 0;
static volatile bool s_hashing = false;
static volatile int s_state = LCD_WAITING;
static char s_why[48] = "";
static volatile int64_t s_builtAtUs = 0;

// crash tracking in a tiny own NVS namespace, written directly (the flat config is flushed
// asynchronously, too late for a marker that must survive a crash a moment later).
// try = build in progress, fail = consecutive failed builds, skip = stock-screens boot done
static const int MAX_FAILS = 2;
static const char *NS = "hclcd";

static uint8_t nvGet(const char *k)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, k, &v);
        nvs_close(h);
    }
    return v;
}

static void nvSet(const char *k, uint8_t v)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
        uint8_t old = 0xff;
        if (nvs_get_u8(h, k, &old) != ESP_OK || old != v) {
            nvs_set_u8(h, k, v);
            nvs_commit(h);
        }
        nvs_close(h);
    }
}

void lcdMarkMiningStarted()
{
    if (!s_miningStartUs) s_miningStartUs = esp_timer_get_time();
}

bool lcdAppReady()
{
    if (!s_miningStartUs || !bootReached(BOOT_WEB)) return false;
    return esp_timer_get_time() - s_miningStartUs >= 15LL * 1000000LL;
}

void lcdMarkHashing()
{
    s_hashing = true;
}

bool lcdIsHashing()
{
    return s_hashing;
}

bool lcdMiningStarted()
{
    return s_miningStartUs != 0;
}

bool lcdBuildReady()
{
    if (!s_miningStartUs || !bootReached(BOOT_WEB)) return false;
    int64_t elapsed = esp_timer_get_time() - s_miningStartUs;
    // v2.1: keep boot loading screen until OS is loaded AND miner is actively hashing (45 s safety cap if pools offline)
    if (s_hashing) return elapsed >= 2LL * 1000000LL;
    return elapsed >= 45LL * 1000000LL;
}

bool lcdBuildExpected()
{
    if (nvGet("try")) return false; // the last build never finished: lcdBuildBegin() decides
    int fails = nvGet("fail");
    if (fails >= MAX_FAILS) return false;
    if (fails > 0 && !nvGet("skip")) return false;
    return true;
}

bool lcdScreensEnabled()
{
    return Config::cfgGetU16("hc_lcd", 1) != 0;
}

void lcdSetScreensEnabled(bool en)
{
    Config::cfgSetU16("hc_lcd", en ? 1 : 0);
    nvSet("fail", 0);
    nvSet("skip", 0);
}

bool lcdBuildBegin()
{
    int fails = nvGet("fail");
    if (nvGet("try")) {
        // the previous boot started building the screens and never finished
        fails++;
        nvSet("fail", (uint8_t) fails);
        nvSet("try", 0);
        ESP_LOGE(TAG, "hcukOS LCD screens did not finish building last boot (%d failure(s))", fails);
    }
    if (fails >= MAX_FAILS) {
        lcdSetState(LCD_FALLBACK, "failed on earlier boots - re-enable on the Splash page");
        return false;
    }
    if (fails > 0 && !nvGet("skip")) {
        // one boot with the stock screens after a failure, then one more try
        nvSet("skip", 1);
        lcdSetState(LCD_FALLBACK, "failed last boot - stock screens this boot");
        return false;
    }
    nvSet("skip", 0);
    nvSet("try", 1);
    return true;
}

void lcdBuildDone(bool ok, const char *why)
{
    nvSet("try", 0);
    if (ok) {
        nvSet("fail", 0);
        s_builtAtUs = esp_timer_get_time();
        lcdSetState(LCD_ACTIVE, "");
    } else {
        nvSet("fail", (uint8_t) (nvGet("fail") + 1));
        lcdSetState(LCD_FALLBACK, why ? why : "build failed");
    }
}

void lcdSetState(int state, const char *why)
{
    s_state = state;
    snprintf(s_why, sizeof(s_why), "%s", why ? why : "");
    ESP_LOGI(TAG, "LCD screens: state %d %s", state, s_why);
}

int lcdState()
{
    return s_state;
}

void lcdToJson(JsonObject o)
{
    static const char *names[] = {"waiting", "active", "fallback", "disabled", "safe"};
    int st = s_state;
    o["screens"] = lcdScreensEnabled();
    o["state"] = names[st >= 0 && st <= 4 ? st : 0];
    o["reason"] = (const char *) s_why;
    o["appReady"] = lcdAppReady();
    o["failures"] = nvGet("fail");
    // v2.0.0-alpha.4 (additive): boot timing in seconds since power-up, 0 = not yet
    o["miningAtS"] = (int) (s_miningStartUs / 1000000LL);
    o["builtAtS"] = (int) (s_builtAtUs / 1000000LL);
}

} // namespace hc
