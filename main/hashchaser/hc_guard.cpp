// hcukOS beta3 - boot-loop guard, start-up/liveness watchdog, stratum-lock watchdog and recovery
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_guard.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

#include "global_state.h"
#include "hc_config.h"
#include "hc_version.h"
#include <string.h>
#include "hc_core.h"
#include "nvs_config.h"
#include "stratum/stratum_manager.h"

static const char *TAG = "hc_guard";

// same pin as PIN_BUTTON_1 in displays/displayDriver.h. GPIO0 (button 2 / BOOT) is a strapping
// pin: holding it at power-up starts the ROM download mode instead of the firmware.
static const gpio_num_t RECOVERY_PIN = (gpio_num_t) 14;
static const int RECOVERY_HOLD_MS = 3000;

namespace hc {

static volatile uint8_t s_safe = SAFE_NONE;
static uint8_t s_bootCount = 0;
static volatile bool s_dispFallback = false; // this boot uses the stock display theme (display fault)
static volatile int s_stages = 0;            // BootStage bits reached
static volatile int64_t s_hb[HB_COUNT] = {};  // last heartbeat per task (esp_timer us, 0 = not running)

static uint8_t nvsGet(const char *key)
{
    uint8_t v = 0;
    nvs_handle_t h;
    if (nvs_open("hcguard", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, key, &v);
        nvs_close(h);
    }
    return v;
}

static void nvsSet(const char *key, uint8_t v)
{
    nvs_handle_t h;
    if (nvs_open("hcguard", NVS_READWRITE, &h) == ESP_OK) {
        uint8_t old = 0xff;
        if (nvs_get_u8(h, key, &old) != ESP_OK || old != v) {
            nvs_set_u8(h, key, v);
            nvs_commit(h);
        }
        nvs_close(h);
    }
}

void recoveryClear(uint8_t reason)
{
    ESP_LOGW(TAG, "recovery (%s): multi-pool manager off, hcukOS profile + schedules cleared", safeReasonName(reason));
    setEnabled(false);
    Config::cfgSetStr("hc_base", "");
    Config::cfgSetStr("hc_sched", "");
    Config::cfgSetStr("hc_perf", "[]"); // item 12a
    Config::flush();
    s_safe = reason;
    nvsSet("safe", reason);
    nvsSet("cnt", 0);
    nvsSet("dispfb", 0);
}

static void enterSafeMode(uint8_t reason)
{
    // keep the user's profile and schedules (only switched off) so they can turn them back on
    ESP_LOGE(TAG, "SAFE MODE (%s): multi-pool manager and schedules disabled, stock display theme and splash",
             safeReasonName(reason));
    if (isEnabled()) setEnabled(false);
    Config::flush();
    s_safe = reason;
    nvsSet("safe", reason);
    nvsSet("cnt", 0);
}

static bool recoveryButtonHeld()
{
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << RECOVERY_PIN;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&io);
    vTaskDelay(pdMS_TO_TICKS(20));
    if (gpio_get_level(RECOVERY_PIN) != 0) return false;
    ESP_LOGW(TAG, "button 1 held at power-up: keep holding for %d s to clear hcukOS settings", RECOVERY_HOLD_MS / 1000);
    for (int t = 0; t < RECOVERY_HOLD_MS; t += 50) {
        vTaskDelay(pdMS_TO_TICKS(50));
        if (gpio_get_level(RECOVERY_PIN) != 0) {
            ESP_LOGI(TAG, "button released, normal boot");
            return false;
        }
    }
    return true;
}

// rc.4 (item 3): after a firmware update a display-fault flag left by an earlier build is cleared once, so the
// new build boots with the hcukOS LCD theme. Real display faults of the running build are still recorded.
static void clearStaleDisplayFallback()
{
    nvs_handle_t h;
    if (nvs_open("hcguard", NVS_READWRITE, &h) != ESP_OK) return;
    char prev[40] = {};
    size_t len = sizeof(prev);
    bool have = nvs_get_str(h, "fwver", prev, &len) == ESP_OK;
    if (!have || strncmp(prev, HCUKOS_VERSION, sizeof(prev)) != 0) {
        uint8_t fb = 0;
        if (nvs_get_u8(h, "dispfb", &fb) == ESP_OK && fb) {
            nvs_set_u8(h, "dispfb", 0);
            ESP_LOGW(TAG, "firmware changed (%s -> %s): earlier display-fault flag cleared", have ? prev : "unknown", HCUKOS_VERSION);
        }
        nvs_set_str(h, "fwver", HCUKOS_VERSION);
        nvs_commit(h);
    }
    nvs_close(h);
}

void guardEarly()
{
    clearStaleDisplayFallback();
    s_safe = nvsGet("safe");
    s_dispFallback = nvsGet("dispfb") != 0;
    if (s_dispFallback) ESP_LOGW(TAG, "display fault on an earlier boot: using the stock display theme");

    if (recoveryButtonHeld()) {
        recoveryClear(SAFE_BUTTON);
        return;
    }

    uint8_t next = bootGuardNext(nvsGet("cnt"));
    s_bootCount = next;
    ESP_LOGI(TAG, "boot %d without a healthy run (limit %d)", next, BOOTGUARD_LIMIT);
    if (bootGuardTrip(next)) {
        // beta3: always, also when no hcukOS feature is configured (safe mode = stock display theme,
        // stock splash, multi-pool manager + schedules off)
        enterSafeMode(SAFE_BOOTLOOP);
        return;
    }
    nvsSet("cnt", next);
}

int safeReason() { return s_safe; }
bool safeMode() { return s_safe != SAFE_NONE; }

void safeClear()
{
    if (s_safe == SAFE_NONE && !s_dispFallback) return;
    ESP_LOGI(TAG, "leaving safe mode (settings saved)");
    s_safe = SAFE_NONE;
    nvsSet("safe", 0);
    nvsSet("dispfb", 0); // the next boot tries the hcukOS display theme again
}

bool displayFallback() { return s_dispFallback; }

// A boot that dies (panic / reset) while the display is being initialised leaves "dinit" = 1.
// Two such boots in a row: the display is skipped (no LCD) so WiFi, web and mining still run;
// the third boot tries again with the stock theme, and so on.
bool displayInitBegin()
{
    uint8_t crashes = nvsGet("dcrash");
    if (nvsGet("dinit")) {
        crashes = crashes >= 250 ? 250 : crashes + 1;
        nvsSet("dcrash", crashes);
        nvsSet("dispfb", 1);
        s_dispFallback = true;
        ESP_LOGE(TAG, "previous boot died during the display init (%d in a row)", crashes);
    }
    if (displaySkip(crashes)) {
        ESP_LOGE(TAG, "display init skipped this boot (no LCD); web and mining run normally");
        nvsSet("dinit", 0);
        nvsSet("dcrash", crashes >= 250 ? 250 : crashes + 1); // every 3rd boot tries the display again
        return false;
    }
    nvsSet("dinit", 1);
    return true;
}

void displayInitDone(bool ok)
{
    nvsSet("dinit", 0);
    if (ok) {
        nvsSet("dcrash", 0);
        bootMark(BOOT_DISPLAY);
    }
}

void displayFault(const char *why)
{
    ESP_LOGE(TAG, "DISPLAY FAULT (%s): WiFi, web and mining keep running; next boot uses the stock display theme",
             why);
    nvsSet("dispfb", 1);
}

void bootMark(int stage)
{
    s_stages |= stage;
}

bool bootReached(int stage) { return (s_stages & stage) != 0; }

void heartbeat(int who)
{
    if (who >= 0 && who < HB_COUNT) s_hb[who] = esp_timer_get_time();
}

void heartbeatStop(int who)
{
    if (who >= 0 && who < HB_COUNT) s_hb[who] = 0;
}

void guardToJson(JsonObject obj)
{
    obj["safeMode"] = safeMode();
    obj["reason"] = safeReasonName(s_safe);
    obj["bootCount"] = s_bootCount;
    obj["displayFallback"] = (bool) s_dispFallback;
    obj["displayUp"] = bootReached(BOOT_DISPLAY);
    obj["webUp"] = bootReached(BOOT_WEB);
}

static void forceRestart(uint8_t reason, const char *msg)
{
    ESP_LOGE(TAG, "%s: restarting (counts towards the boot-loop guard -> safe mode on the 3rd time)", msg);
    // the boot counter is still > 0 (only cleared after a healthy run), so repeated hangs reach
    // BOOTGUARD_LIMIT and the next boot enters safe mode
    (void) reason;
    vTaskDelay(pdMS_TO_TICKS(1500)); // let the config flush task write
    esp_restart();
}

static void guardTask(void *)
{
    LockWatch watch;
    HealthGate gate;
    BootWatch boot;
    watch.init(esp_timer_get_time());
    // beta3: the task watchdog also covers this task (a hung guard reboots the miner)
    bool wdt = esp_task_wdt_add(NULL) == ESP_OK;
    if (!wdt) ESP_LOGW(TAG, "could not subscribe to the task watchdog");
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(2000));
        if (wdt) esp_task_wdt_reset();
        int64_t now = esp_timer_get_time();
        StratumManager *mgr = STRATUM_MANAGER;
        bool hcMgr = mgr && mgr->isHcManager();
        bool got = hcMgr ? mgr->lockProbe() : true;
        if (hcMgr && watch.step(now, got)) {
            ESP_LOGE(TAG, "stratum manager lock stuck for %llds (deadlock): forcing safe mode and restarting",
                     (long long) (LOCK_STUCK_US / 1000000LL));
            enterSafeMode(SAFE_DEADLOCK);
            vTaskDelay(pdMS_TO_TICKS(1500)); // let the config flush task write
            esp_restart();
        }
        if (!hcMgr) watch.init(now);

        // start-up / liveness
        bool shutdown = POWER_MANAGEMENT_MODULE.isShutdown(); // the system task suspends itself on shutdown
        int64_t sysHb = shutdown ? 0 : s_hb[HB_SYSTEM];
        // rc.3: the LCD watch is paused while the miner is shut down (OTA update: long flash erase / write, then a
        // reboot). rc.2 could record a display fault during a GitHub update, so the next boot used the stock LCD theme.
        int64_t lvglHb = shutdown ? 0 : s_hb[HB_LVGL];
        switch (boot.step(now, bootReached(BOOT_WEB), sysHb, bootReached(BOOT_DISPLAY), lvglHb)) {
        case BootWatch::RESTART_NO_WEB:
            forceRestart(SAFE_HANG, "start-up hang: web server not started within 90 s");
            break;
        case BootWatch::RESTART_SYS_STALL:
            forceRestart(SAFE_HANG, "system task stalled for 300 s");
            break;
        case BootWatch::DISPLAY_FAULT:
            displayFault("LVGL task stalled for 60 s");
            break;
        default:
            break;
        }

        if (gate.step(now, watch.freeWithin(now, 10LL * 1000000LL), bootReached(BOOT_WEB))) {
            nvsSet("cnt", 0);
            s_bootCount = 0;
            ESP_LOGI(TAG, "healthy for 60 s, boot-loop counter cleared");
        }
    }
}

void guardStart()
{
    static bool started = false;
    if (started) return;
    started = true;
    // internal RAM stack: this task writes NVS
    if (xTaskCreate(guardTask, "hc_guard", 3584, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "could not start the guard task");
    }
}

} // namespace hc
