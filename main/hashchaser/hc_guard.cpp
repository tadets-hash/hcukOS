// hcukOS beta2 - boot-loop guard, stratum-lock watchdog and recovery
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_guard.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

#include "global_state.h"
#include "hc_config.h"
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

static bool hcConfigured()
{
    if (isEnabled()) return true;
    char *sch = Config::cfgGetStrAlloc("hc_sched", "");
    bool any = sch && sch[0] && strcmp(sch, "[]") != 0;
    free(sch);
    return any;
}

void recoveryClear(uint8_t reason)
{
    ESP_LOGW(TAG, "recovery (%s): multi-pool manager off, hcukOS profile + schedules cleared", safeReasonName(reason));
    setEnabled(false);
    Config::cfgSetStr("hc_base", "");
    Config::cfgSetStr("hc_sched", "");
    Config::flush();
    s_safe = reason;
    nvsSet("safe", reason);
    nvsSet("cnt", 0);
}

static void enterSafeMode(uint8_t reason)
{
    // keep the user's profile and schedules (only switched off) so they can turn them back on
    ESP_LOGE(TAG, "SAFE MODE (%s): multi-pool manager and schedules disabled, booting stock-like",
             safeReasonName(reason));
    setEnabled(false);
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

void guardEarly()
{
    s_safe = nvsGet("safe");

    if (recoveryButtonHeld()) {
        recoveryClear(SAFE_BUTTON);
        return;
    }

    uint8_t next = bootGuardNext(nvsGet("cnt"));
    s_bootCount = next;
    ESP_LOGI(TAG, "boot %d without a healthy run (limit %d)", next, BOOTGUARD_LIMIT);
    if (bootGuardTrip(next)) {
        if (hcConfigured()) {
            enterSafeMode(SAFE_BOOTLOOP);
        } else {
            nvsSet("cnt", 0); // nothing hcukOS-specific to switch off
        }
        return;
    }
    nvsSet("cnt", next);
}

int safeReason() { return s_safe; }
bool safeMode() { return s_safe != SAFE_NONE; }

void safeClear()
{
    if (s_safe == SAFE_NONE) return;
    ESP_LOGI(TAG, "leaving safe mode (settings saved)");
    s_safe = SAFE_NONE;
    nvsSet("safe", 0);
}

void guardToJson(JsonObject obj)
{
    obj["safeMode"] = safeMode();
    obj["reason"] = safeReasonName(s_safe);
    obj["bootCount"] = s_bootCount;
}

static void guardTask(void *)
{
    LockWatch watch;
    HealthGate gate;
    watch.init(esp_timer_get_time());
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(2000));
        int64_t now = esp_timer_get_time();
        StratumManager *mgr = STRATUM_MANAGER;
        bool hcMgr = mgr && mgr->hcRole(0) >= 0;
        bool got = hcMgr ? mgr->lockProbe() : true;
        if (hcMgr && watch.step(now, got)) {
            ESP_LOGE(TAG, "stratum manager lock stuck for %llds (deadlock): forcing safe mode and restarting",
                     (long long) (LOCK_STUCK_US / 1000000LL));
            enterSafeMode(SAFE_DEADLOCK);
            vTaskDelay(pdMS_TO_TICKS(1500)); // let the config flush task write
            esp_restart();
        }
        if (!hcMgr) watch.init(now);
        if (gate.step(now, watch.freeWithin(now, 10LL * 1000000LL))) {
            nvsSet("cnt", 0);
            s_bootCount = 0;
            ESP_LOGI(TAG, "healthy for 60 s, boot-loop counter cleared");
        }
    }
}

void guardStart()
{
    // internal RAM stack: this task writes NVS
    xTaskCreate(guardTask, "hc_guard", 3072, NULL, 4, NULL);
}

} // namespace hc
