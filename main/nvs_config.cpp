#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_config.h"
#include "macros.h"
#include "ArduinoJson.h"
#include "psram_allocator.h"

#include <pthread.h>
#include "esp_flash.h"
#include "esp_random.h"
#include "hashchaser/hc_cfgstore.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

#define NVS_CONFIG_NAMESPACE "main"
#define NVS_JSON_KEY         "json_cfg"
#define NVS_TOKEN_KEY        "cfgtok"   // v2.0.0-alpha.3: binds the raw-flash settings store to this NVS
#define SLIM_TOKEN_KEY       "_cfgtok"  // same token, inside the small NVS copy (survives an older firmware erasing NVS_TOKEN_KEY)

namespace hc { void factoryDefaults(JsonDocument &doc); } // hc_config.cpp (rc.2 item 14)

namespace Config
{

static const char *TAG = "nvs_config";

// ---------------------------------------------------------------------------
// In-memory config state
// ---------------------------------------------------------------------------
//
// Runtime code, including tasks with PSRAM-backed stacks, only reads/writes
// this document. NVS access is centralized here so the actual flash write path
// can run from a normal FreeRTOS task.

static PSRAMAllocator s_allocator;
static JsonDocument   s_doc(&s_allocator);
static pthread_mutex_t s_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool s_dirty       = false;
static bool s_initialized = false;

// The flush task is intentionally created with xTaskCreate(), not
// xTaskCreatePSRAM(). It is the only async path that writes config to NVS.
#define FLUSH_BIT BIT0
static EventGroupHandle_t s_flush_eg = nullptr;

// ---------------------------------------------------------------------------
// v2.0.0-alpha.3: settings document in raw flash (two 32 KB slots), small copy in NVS
// ---------------------------------------------------------------------------
struct EspRawFlash : hc::FlashIf {
    bool read(uint32_t a, void *d, size_t n) override { return esp_flash_read(esp_flash_default_chip, d, a, n) == ESP_OK; }
    bool erase(uint32_t a, size_t n) override { return esp_flash_erase_region(esp_flash_default_chip, a, n) == ESP_OK; }
    bool write(uint32_t a, const void *src, size_t n) override { return esp_flash_write(esp_flash_default_chip, src, a, n) == ESP_OK; }
};
static EspRawFlash s_rawFlash;
static hc::CfgStore s_store(s_rawFlash);
static bool     s_rawEnabled = false;   // flash big enough for the store
static bool     s_usingRaw = false;     // the document was loaded from / is written to the raw store
static uint32_t s_token = 0;
static bool     s_tokenInNvs = false;
static uint32_t s_slimCrc = 0;
static struct {
    bool lastOk = true;
    char lastError[48] = "";
    bool slimOk = true;
    uint32_t slimBytes = 0;
    uint32_t writes = 0, failures = 0;
} s_stat;

static void statErr(const char *m) { snprintf(s_stat.lastError, sizeof(s_stat.lastError), "%s", m); }

// small NVS copy: every key that is not an hcukOS key (Wi-Fi, stock pools 1/2, fan, ...) + the token
static bool slim_sync(uint32_t token)
{
    JsonDocument slim(&s_allocator);
    for (JsonPairConst kv : s_doc.as<JsonObjectConst>())
        if (hc::cfgSlimKeep(kv.key().c_str())) slim[kv.key()] = kv.value();
    slim[SLIM_TOKEN_KEY] = token;
    size_t len = measureJson(slim);
    char *buf = (char *) MALLOC(len + 1);
    if (!buf) return false;
    serializeJson(slim, buf, len + 1);
    uint32_t crc = hc::cfgCrcUpdate(0, buf, len);
    bool ok = true;
    if (crc != s_slimCrc) {
        nvs_handle h;
        ok = false;
        if (nvs_open(NVS_CONFIG_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
            esp_err_t err = nvs_set_blob(h, NVS_JSON_KEY, buf, len);
            if (err == ESP_ERR_NVS_NOT_ENOUGH_SPACE || err == ESP_ERR_NVS_VALUE_TOO_LONG) {
                // the old big copy still fills the partition (first boot after the update): the raw store is verified, drop it
                nvs_erase_key(h, NVS_JSON_KEY);
                nvs_commit(h);
                err = nvs_set_blob(h, NVS_JSON_KEY, buf, len);
            }
            if (err == ESP_OK) err = nvs_commit(h);
            ok = err == ESP_OK;
            if (!ok) ESP_LOGW(TAG, "small NVS copy not written: %s", esp_err_to_name(err));
            nvs_close(h);
        }
        if (ok) { s_slimCrc = crc; s_stat.slimBytes = (uint32_t) len; }
    }
    s_stat.slimOk = ok;
    free(buf);
    return ok;
}

static bool nvs_set_token(uint32_t token)
{
    nvs_handle h;
    if (nvs_open(NVS_CONFIG_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_set_u32(h, NVS_TOKEN_KEY, token);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err == ESP_OK;
}

static void nvs_drop_token()
{
    nvs_handle h;
    if (nvs_open(NVS_CONFIG_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_key(h, NVS_TOKEN_KEY);
    nvs_commit(h);
    nvs_close(h);
}

// Serialize s_doc and persist it. Caller must hold s_mutex.
static bool write_to_nvs()
{
    size_t len = measureJson(s_doc) + 1;
    char *buf = (char *) MALLOC(len);
    if (!buf) {
        ESP_LOGE(TAG, "flush: MALLOC failed (%u bytes)", (unsigned) len);
        statErr("out of memory");
        return false;
    }
    serializeJson(s_doc, buf, len);
    s_stat.writes++;

    // 1) raw flash store (authoritative)
    if (s_rawEnabled) {
        if (!s_tokenInNvs) {
            if (!s_token) s_token = esp_random() | 1u;
            s_tokenInNvs = nvs_set_token(s_token);
            if (!s_tokenInNvs) ESP_LOGW(TAG, "token not written to NVS: using the NVS document this time");
        }
        if (s_tokenInNvs) {
            if (s_store.save(buf, len - 1, s_token)) {
                s_usingRaw = true;
                s_stat.lastOk = true;
                s_stat.lastError[0] = 0;
                ESP_LOGI(TAG, "Config flushed to raw flash (%u bytes, slot %c, seq %u)", (unsigned) (len - 1),
                         s_store.activeSlot() ? 'B' : 'A', (unsigned) s_store.seq());
                free(buf);
                slim_sync(s_token); // best effort; a failure here never fails the save
                return true;
            }
            ESP_LOGE(TAG, "raw flash settings write failed (%u bytes)", (unsigned) (len - 1));
        }
    }

    // 2) fallback (flash too small / raw write failed): the whole document as one NVS blob, as before
    bool ok = false;
    nvs_handle h;
    esp_err_t err = nvs_open(NVS_CONFIG_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, NVS_JSON_KEY, buf, len - 1);
        if (err == ESP_OK) {
            err = nvs_commit(h);
            if (err == ESP_OK) {
                ok = true;
                ESP_LOGI(TAG, "Config flushed to NVS (%u bytes)", (unsigned)(len - 1));
            } else {
                ESP_LOGE(TAG, "nvs_commit failed: %s", esp_err_to_name(err));
            }
        } else {
            ESP_LOGE(TAG, "nvs_set_blob failed: %s", esp_err_to_name(err));
        }
        if (ok && s_tokenInNvs) {
            // the NVS copy is now the newest one: stop trusting the older raw copy
            nvs_erase_key(h, NVS_TOKEN_KEY);
            nvs_commit(h);
            s_tokenInNvs = false;
            s_usingRaw = false;
            s_slimCrc = 0;
        }
        nvs_close(h);
    } else {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
    }
    s_stat.lastOk = ok;
    if (!ok) { s_stat.failures++; statErr(err == ESP_ERR_NVS_NOT_ENOUGH_SPACE ? "NVS full" : esp_err_to_name(err)); }
    else s_stat.lastError[0] = 0;
    free(buf);
    return ok;
}

static void flush_task(void *)
{
    ESP_LOGI(TAG, "Flush task started");
    int retries = 0;
    for (;;) {
        xEventGroupWaitBits(s_flush_eg, FLUSH_BIT, pdTRUE, pdFALSE, portMAX_DELAY);
        // Small delay to batch rapid successive sets
        vTaskDelay(pdMS_TO_TICKS(100));
        // Clear any bits that arrived during the delay
        xEventGroupClearBits(s_flush_eg, FLUSH_BIT);

        bool failed = false;
        {
            PThreadGuard guard(s_mutex);
            if (!s_dirty) continue;
            if (write_to_nvs()) {
                s_dirty = false;
                retries = 0;
            } else {
                failed = true;
            }
        }
        if (failed && retries < 3) {
            // v2.0.0-alpha.3: a failed write is retried (the change is only in RAM until it succeeds)
            retries++;
            vTaskDelay(pdMS_TO_TICKS(4000));
            xEventGroupSetBits(s_flush_eg, FLUSH_BIT);
        }
    }
}

// ---------------------------------------------------------------------------
// Migration: old individual NVS keys -> flat JSON document
//
// Keep the schema flat and sparse: copy only legacy keys that actually exist.
// Missing keys stay missing so board/runtime defaults continue to work exactly
// like they did with direct NVS access.
// ---------------------------------------------------------------------------

// rc.3: number of keys migrate_from_legacy() really found in NVS (it also adds synthetic defaults such as
// the VReg overheat temp, so s_doc.size() is never 0 after it on dual-fan boards)
static int s_legacyKeysFound = 0;

static void migrate_from_legacy(nvs_handle h)
{
    s_legacyKeysFound = 0;
    ESP_LOGI(TAG, "Migrating legacy NVS keys to JSON config ...");

    auto copyStr = [&](const char *key) {
        size_t size = 0;
        if (nvs_get_str(h, key, NULL, &size) != ESP_OK || size == 0) {
            return;
        }
        char *value = (char *) MALLOC(size);
        if (!value) {
            ESP_LOGW(TAG, "migration: no memory for key %s", key);
            return;
        }
        if (nvs_get_str(h, key, value, &size) == ESP_OK) {
            s_doc[key] = value;
            s_legacyKeysFound++;
        }
        free(value);
    };

    auto copyU16 = [&](const char *key) {
        uint16_t value = 0;
        if (nvs_get_u16(h, key, &value) == ESP_OK) {
            s_doc[key] = value;
            s_legacyKeysFound++;
        }
    };

    auto copyU64 = [&](const char *key) {
        uint64_t value = 0;
        if (nvs_get_u64(h, key, &value) == ESP_OK) {
            s_doc[key] = value;
            s_legacyKeysFound++;
        }
    };

    const char *string_keys[] = {
        NVS_CONFIG_WIFI_SSID,
        NVS_CONFIG_WIFI_PASS,
        NVS_CONFIG_HOSTNAME,
        NVS_CONFIG_STRATUM_URL,
        NVS_CONFIG_STRATUM_USER,
        NVS_CONFIG_STRATUM_PASS,
        NVS_CONFIG_STRATUM_FALLBACK_URL,
        NVS_CONFIG_STRATUM_FALLBACK_USER,
        NVS_CONFIG_STRATUM_FALLBACK_PASS,
        NVS_CONFIG_INFLUX_URL,
        NVS_CONFIG_INFLUX_TOKEN,
        NVS_CONFIG_INFLUX_BUCKET,
        NVS_CONFIG_INFLUX_ORG,
        NVS_CONFIG_INFLUX_PREFIX,
        NVS_CONFIG_ALERT_DISCORD_URL,
        NVS_CONFIG_SWARM,
        NVS_CONFIG_OTP_SECRET,
        NVS_CONFIG_OTP_SESSION_KEY,
        NVS_CONFIG_SV2_AUTHORITY_PUBKEY,
        NVS_CONFIG_FB_SV2_AUTHORITY_PUBKEY,
    };

    const char *u16_keys[] = {
        NVS_CONFIG_STRATUM_PORT,
        NVS_CONFIG_STRATUM_ENONCE_SUB,
        NVS_CONFIG_STRATUM_TLS,
        NVS_CONFIG_STRATUM_KEEPALIVE,
        NVS_CONFIG_STRATUM_FALLBACK_PORT,
        NVS_CONFIG_STRATUM_FALLBACK_ENONCE_SUB,
        NVS_CONFIG_STRATUM_FALLBACK_TLS,
        NVS_CONFIG_ASIC_FREQ,
        NVS_CONFIG_ASIC_VOLTAGE,
        NVS_CONFIG_ASIC_JOB_INTERVAL,
        NVS_CONFIG_FLIP_SCREEN,
        NVS_CONFIG_INVERT_SCREEN,
        NVS_CONFIG_FAN_PWM_POLARITY,
        NVS_CONFIG_AUTO_FAN_SPEED,
        NVS_CONFIG_FAN_SPEED,
        NVS_CONFIG_SELF_TEST,
        NVS_CONFIG_AUTO_SCREEN_OFF,
        NVS_CONFIG_OVERHEAT_TEMP,
        NVS_CONFIG_INFLUX_ENABLE,
        NVS_CONFIG_INFLUX_PORT,
        NVS_CONFIG_PID_TARGET_TEMP,
        NVS_CONFIG_PID_P,
        NVS_CONFIG_PID_I,
        NVS_CONFIG_PID_D,
        NVS_CONFIG_FAN1_SPEED,
        NVS_CONFIG_FAN1_MODE,
        NVS_CONFIG_FAN1_PID_TEMP,
        NVS_CONFIG_FAN1_PID_P,
        NVS_CONFIG_FAN1_PID_I,
        NVS_CONFIG_FAN1_PID_D,
        NVS_CONFIG_FAN1_OVERHEAT,
        NVS_CONFIG_FAN_PID_USE_MAX,
        NVS_CONFIG_ALERT_DISCORD_WATCHDOG_ENABLE,
        NVS_CONFIG_ALERT_DISCORD_BLOCK_FOUND_ENABLE,
        NVS_CONFIG_ALERT_DISCORD_BEST_DIFF,
        NVS_CONFIG_ALERT_DISCORD_COINBASE_VERIFY,
        NVS_CONFIG_SHOW_BLOCK_FOUND_ENABLE,
        NVS_CONFIG_CAN_ENABLED,
        NVS_CONFIG_COINBASE_VERIFY_MODE,
        NVS_CONFIG_COINBASE_MAX_FEE,
        NVS_CONFIG_COINBASE_VERIFY_FORCE,
        NVS_CONFIG_FB_COINBASE_VERIFY_MODE,
        NVS_CONFIG_FB_COINBASE_MAX_FEE,
        NVS_CONFIG_FB_COINBASE_VERIFY_FORCE,
        NVS_CONFIG_OTP_ENABLED,
        NVS_CONFIG_OTP_USED_MASK,
        NVS_CONFIG_POOL_MODE_BALANCE,
        NVS_CONFIG_POOL_MODE,
        NVS_CONFIG_STRATUM_PROTOCOL,
        NVS_CONFIG_SV2_CHANNEL_TYPE,
        NVS_CONFIG_FB_STRATUM_PROTOCOL,
        NVS_CONFIG_FB_SV2_CHANNEL_TYPE,
    };

    const char *u64_keys[] = {
        NVS_CONFIG_STRATUM_DIFFICULTY,
        NVS_CONFIG_VR_FREQUENCY,
        NVS_CONFIG_BEST_DIFF,
        NVS_TOTAL_FOUND_BLOCKS,
        NVS_CONFIG_OTP_LAST_STEP,
        NVS_CONFIG_OTP_BOOT_ID,
    };

    for (const char *key : string_keys) copyStr(key);
    for (const char *key : u16_keys) copyU16(key);
    for (const char *key : u64_keys) copyU64(key);

    if (s_doc[NVS_CONFIG_OVERHEAT_TEMP].is<uint16_t>() &&
        s_doc[NVS_CONFIG_OVERHEAT_TEMP].as<uint16_t>() == 0) {
        s_doc[NVS_CONFIG_OVERHEAT_TEMP] = 70;
        ESP_LOGW(TAG, "Overheat temp 0 not allowed, set to 70");
    }
    if (s_doc[NVS_CONFIG_AUTO_FAN_SPEED].is<uint16_t>() &&
        s_doc[NVS_CONFIG_AUTO_FAN_SPEED].as<uint16_t>() == 1) {
        s_doc[NVS_CONFIG_AUTO_FAN_SPEED] = 0;
        s_doc[NVS_CONFIG_FAN_SPEED] = 100;
        ESP_LOGW(TAG, "AFC deprecated, set manual 100%%");
    }

    // Migrate VReg overheat temp.
    // Single-fan boards: always disabled (pidUseMax handles VReg temp via PID).
    // Dual-fan boards: inherit ASIC overheat temp if not yet set.
#if defined(NERDAXE) || defined(NERDAXEGAMMA)
    s_doc[NVS_CONFIG_FAN1_OVERHEAT] = 0;
#else
    if (s_doc[NVS_CONFIG_FAN1_OVERHEAT].isNull()) {
        uint16_t vreg_default = s_doc[NVS_CONFIG_OVERHEAT_TEMP].isNull()
                                    ? CONFIG_OVERHEAT_TEMP
                                    : s_doc[NVS_CONFIG_OVERHEAT_TEMP].as<uint16_t>();
        ESP_LOGI(TAG, "Migrating VReg overheat temp from ASIC value: %u°C", vreg_default);
        s_doc[NVS_CONFIG_FAN1_OVERHEAT] = vreg_default;
    }
#endif

    ESP_LOGI(TAG, "Migration done (%u bytes in doc)", s_doc.memoryUsage());
}

// ═══════════════════════════════════════════════════════════════════════════
// Flush
// ═══════════════════════════════════════════════════════════════════════════

// Synchronous flush is only used during boot, before any PSRAM-stack tasks are
// running. Once the flush task exists, Config::flush() only signals it.
static void flush_sync()
{
    PThreadGuard guard(s_mutex);

    if (!s_dirty) return;

    if (write_to_nvs()) {
        s_dirty = false;
    }
}

void flush()
{
    if (s_flush_eg) {
        xEventGroupSetBits(s_flush_eg, FLUSH_BIT);
    } else {
        flush_sync();
    }
}

bool flushAndWait(int timeout_ms)
{
    flush();
    if (!s_flush_eg) return true;
    if (timeout_ms < 50) timeout_ms = 50;
    int waited = 0;
    while (waited < timeout_ms) {
        {
            PThreadGuard guard(s_mutex);
            if (!s_dirty) return true;
        }
        int step = timeout_ms - waited < 20 ? timeout_ms - waited : 20;
        vTaskDelay(pdMS_TO_TICKS(step));
        waited += step;
    }
    PThreadGuard guard(s_mutex);
    if (!s_dirty) return true;
    ESP_LOGE(TAG, "flushAndWait: still dirty after %d ms (NVS write failed or queued)", timeout_ms);
    return false;
}


// After the config lives in the json_cfg blob, the old per-key copies in the
// "main" namespace are wasted space. The NVS partition is only 24 KB and is
// shared with hcbest, hchist, hcguard, hcsplash and the LCD namespace, so those
// leftovers can make a later nvs_set_blob fail. New keys (pool names, coin, …)
// then exist only in RAM and vanish on restart. Safe: only run when json_cfg
// is already stored.
static void erase_legacy_individual_keys(nvs_handle h)
{
    size_t blob = 0;
    if (nvs_get_blob(h, NVS_JSON_KEY, NULL, &blob) != ESP_OK || blob == 0) return;

    char keys[96][NVS_KEY_NAME_MAX_SIZE];
    int n = 0, passes = 0, erased = 0;
    do {
        n = 0;
        nvs_iterator_t it = NULL;
        esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, NVS_CONFIG_NAMESPACE, NVS_TYPE_ANY, &it);
        while (err == ESP_OK && n < 96) {
            nvs_entry_info_t info;
            if (nvs_entry_info(it, &info) == ESP_OK && strcmp(info.key, NVS_JSON_KEY) != 0 && strcmp(info.key, NVS_TOKEN_KEY) != 0) {
                snprintf(keys[n], sizeof(keys[0]), "%s", info.key);
                n++;
            }
            err = nvs_entry_next(&it);
        }
        nvs_release_iterator(it);
        for (int i = 0; i < n; i++) {
            if (nvs_erase_key(h, keys[i]) == ESP_OK) erased++;
        }
        passes++;
    } while (n == 96 && passes < 8);

    if (erased) {
        nvs_commit(h);
        ESP_LOGI(TAG, "erased %d leftover individual NVS keys (config is in json_cfg, %u bytes)",
                 erased, (unsigned) blob);
    }
}

// ═══════════════════════════════════════════════════════════════════════════
// Init
// ═══════════════════════════════════════════════════════════════════════════

void init()
{
    if (s_initialized) return;

    nvs_handle h;
    esp_err_t err = nvs_open(NVS_CONFIG_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        s_initialized = true;
        return;
    }

    // Try to load existing flat JSON config blob
    size_t blob_size = 0;
    err = nvs_get_blob(h, NVS_JSON_KEY, NULL, &blob_size);
    bool nvsBlank = false; // rc.3 (fresh-install defaults)

    if (err == ESP_OK && blob_size > 0) {
        char *buf = (char *) MALLOC(blob_size + 1);
        if (buf && nvs_get_blob(h, NVS_JSON_KEY, buf, &blob_size) == ESP_OK) {
            buf[blob_size] = '\0';
            DeserializationError de = deserializeJson(s_doc, buf);
            free(buf);
            if (de) {
                ESP_LOGW(TAG, "JSON parse failed (%s), re-migrating", de.c_str());
                s_doc.clear();
                migrate_from_legacy(h);
                s_dirty = true;
            } else {
                ESP_LOGI(TAG, "Loaded JSON config (%u bytes)", (unsigned) blob_size);
            }
        } else {
            free(buf);
            migrate_from_legacy(h);
            s_dirty = true;
        }
    } else {
        // No json_cfg blob -> migrate from individual NVS keys
        migrate_from_legacy(h);
        s_dirty = true;
        // rc.3: no JSON blob and not a single legacy key -> the settings NVS is blank (fresh install / factory reset)
        nvsBlank = s_legacyKeysFound == 0;
    }

    // ---- v2.0.0-alpha.3: raw-flash settings store -------------------------------------------------
    uint32_t nvsTok = 0;
    bool nvsTokSet = nvs_get_u32(h, NVS_TOKEN_KEY, &nvsTok) == ESP_OK;
    nvs_close(h);
    {
        // the token also rides in the small NVS copy (an older firmware may have erased the separate key)
        if (s_doc[SLIM_TOKEN_KEY].is<uint32_t>()) {
            if (!nvsTokSet) { nvsTok = s_doc[SLIM_TOKEN_KEY].as<uint32_t>(); nvsTokSet = true; }
            s_doc.remove(SLIM_TOKEN_KEY);
        }
        uint32_t flashSize = 0;
        esp_flash_get_size(esp_flash_default_chip, &flashSize);
        s_rawEnabled = flashSize >= hc::CFG_FLASH_END;
        long rawLen = s_rawEnabled ? s_store.load(nullptr, 0) : -1;
        bool nvsHasDoc = blob_size > 0 || s_doc.size() > 0;
        hc::CfgBoot plan = hc::cfgBootPlan(rawLen >= 0, s_store.token(), nvsTokSet, nvsTok, nvsHasDoc);
        ESP_LOGI(TAG, "settings store: raw %s (%ld bytes), NVS token %s, plan %s", s_rawEnabled ? "on" : "off (flash too small)",
                 rawLen, nvsTokSet ? "set" : "none", plan == hc::CB_USE_RAW ? "use raw" : plan == hc::CB_USE_NVS_MIGRATE ? "migrate from NVS" : "fresh");
        // rc.3: rc.2 tested s_doc.size() == 0 / plan CB_FRESH, which is never true on the NerdQAxe family because
        // migrate_from_legacy() always adds the VReg overheat default (the plan is then "migrate from NVS"), so the
        // donation defaults were never applied. Blank = no JSON blob, no legacy key and no NVS token; any NVS
        // content (every OTA keeps it) still skips this. The boot plan itself is unchanged.
        if (nvsBlank && !nvsTokSet && plan != hc::CB_USE_RAW) {
            // rc.2 (item 14): completely blank settings store (fresh install / factory reset / erased NVS):
            // donation defaults. Never reached on an OTA, where the NVS document or the raw store exists.
            hc::factoryDefaults(s_doc);
            s_dirty = true;
        }
        if (plan == hc::CB_USE_RAW) {
            char *rb = (char *) MALLOC((size_t) rawLen + 1);
            JsonDocument raw(&s_allocator);
            if (rb && s_store.load(rb, (size_t) rawLen + 1) == rawLen && !deserializeJson(raw, rb)) {
                s_doc.clear();
                s_doc.set(raw.as<JsonVariantConst>());
                s_token = nvsTok;
                s_tokenInNvs = true;
                s_usingRaw = true;
                s_dirty = false;
                ESP_LOGI(TAG, "Loaded settings from raw flash (%ld bytes, slot %c, seq %u)", rawLen,
                         s_store.activeSlot() ? 'B' : 'A', (unsigned) s_store.seq());
            } else {
                ESP_LOGE(TAG, "raw settings unreadable, keeping the NVS copy");
            }
            free(rb);
        } else if (plan == hc::CB_USE_NVS_MIGRATE && s_rawEnabled) {
            if (nvsTokSet) { s_token = nvsTok; s_tokenInNvs = true; } // a foreign raw store: overwritten on the first save
            s_dirty = true; // first flush moves the whole document into raw flash
        }
    }

    // Sync flush during boot, before the non-PSRAM flush task is running.
    if (s_dirty) flush_sync();

    // Free space taken by pre-migration per-key copies (same partition as hcbest/hchist).
    {
        nvs_handle h2;
        if (nvs_open(NVS_CONFIG_NAMESPACE, NVS_READWRITE, &h2) == ESP_OK) {
            erase_legacy_individual_keys(h2);
            nvs_close(h2);
        }
    }

    s_initialized = true;

    // Start async flush task
    s_flush_eg = xEventGroupCreate();
    xTaskCreate(flush_task, "cfg_flush", 4096, NULL, 1, NULL);
}

JsonDocument& getDoc()   { return s_doc; }
// hcukOS beta5: settings backup / restore (whole flat config document)
// hcukOS beta5: keys that belong to this device / its security state, never part of a settings
// backup and never overwritten by a restore (OTP secret + replay state, self-test flag, stats,
// boot / safe-mode bookkeeping)
static bool cfgDeviceKey(const char *k)
{
    if (!k) return true;
    if (!strncmp(k, "otp_", 4) || k[0] == '_') return true;
    if (!strcmp(k, "selftest") || !strcmp(k, "bestdiff")) return true;
    if (strstr(k, "boot") || strstr(k, "safe")) return true;
    return false;
}

void cfgExport(JsonObject out)
{
    PThreadGuard guard(s_mutex);
    for (JsonPairConst kv : s_doc.as<JsonObjectConst>()) {
        if (cfgDeviceKey(kv.key().c_str())) continue;
        out[kv.key()] = kv.value();
    }
}

int cfgImport(JsonObjectConst in)
{
    int n = 0;
    {
        PThreadGuard guard(s_mutex);
        for (JsonPairConst kv : in) {
            JsonVariantConst v = kv.value();
            // flat schema only: strings, numbers and booleans
            if (!(v.is<const char *>() || v.is<bool>() || v.is<long long>() || v.is<unsigned long long>() || v.is<double>())) continue;
            const char *k = kv.key().c_str();
            if (!k || !k[0] || strlen(k) > 15 + 16 || cfgDeviceKey(k)) continue;
            s_doc[k] = v;
            n++;
        }
        if (n) s_dirty = true;
    }
    if (n) flush();
    return n;
}

const char *lastError() { return s_stat.lastError; }

// v2.0.0-alpha.3: diagnostics for the System page
void storageToJson(JsonObject o)
{
    nvs_stats_t st;
    if (nvs_get_stats(NULL, &st) == ESP_OK) {
        JsonObject n = o["nvs"].to<JsonObject>();
        n["used"] = st.used_entries;
        n["free"] = st.free_entries;
        n["total"] = st.total_entries;
    }
    PThreadGuard guard(s_mutex);
    JsonObject c = o["settings"].to<JsonObject>();
    c["store"] = s_usingRaw ? "raw flash" : "NVS";
    c["rawAvailable"] = s_rawEnabled;
    c["bytes"] = (uint32_t) measureJson(s_doc);
    c["capacity"] = s_usingRaw || s_rawEnabled ? hc::CFG_MAX_PAYLOAD : 5000u;
    c["slot"] = s_usingRaw ? (s_store.activeSlot() ? "B" : "A") : "-";
    c["seq"] = s_store.seq();
    c["nvsCopyBytes"] = s_stat.slimBytes;
    c["nvsCopyOk"] = s_stat.slimOk;
    c["lastWriteOk"] = s_stat.lastOk;
    c["lastError"] = s_stat.lastError;
    c["writes"] = s_stat.writes;
    c["failures"] = s_stat.failures;
}

void cfgLock()           { pthread_mutex_lock(&s_mutex); }
void cfgUnlock()         { pthread_mutex_unlock(&s_mutex); }

// ═══════════════════════════════════════════════════════════════════════════
// Legacy accessor functions — now backed by in-memory JSON doc
//
// The wrappers in nvs_config.h still use the original flat NVS key names.
// The JSON blob is only the storage container; the config schema remains flat.
// ═══════════════════════════════════════════════════════════════════════════

char* nvs_config_get_string(const char *key, const char *default_value)
{
    PThreadGuard guard(s_mutex);
    if (s_doc[key].is<const char*>()) {
        const char *v = s_doc[key].as<const char*>();
        return v ? strdup(v) : (default_value ? strdup(default_value) : nullptr);
    }
    return default_value ? strdup(default_value) : nullptr;
}

void nvs_config_set_string(const char *key, const char *value)
{
    PThreadGuard guard(s_mutex);
    s_doc[key] = value;
    s_dirty = true;
}

uint16_t nvs_config_get_u16(const char *key, const uint16_t default_value)
{
    PThreadGuard guard(s_mutex);
    return s_doc[key].isNull() ? default_value : s_doc[key].as<uint16_t>();
}

void nvs_config_set_u16(const char *key, const uint16_t value)
{
    PThreadGuard guard(s_mutex);
    s_doc[key] = value;
    s_dirty = true;
}

uint64_t nvs_config_get_u64(const char *key, const uint64_t default_value)
{
    PThreadGuard guard(s_mutex);
    return s_doc[key].isNull() ? default_value : s_doc[key].as<uint64_t>();
}

void nvs_config_set_u64(const char *key, const uint64_t value)
{
    PThreadGuard guard(s_mutex);
    s_doc[key] = value;
    s_dirty = true;
}

bool nvs_config_has_u16(const char *key)
{
    PThreadGuard guard(s_mutex);
    return !s_doc[key].isNull();
}

bool cfgHasKey(const char *path)
{
    PThreadGuard guard(s_mutex);
    return !s_doc[path].isNull();
}

// ═══════════════════════════════════════════════════════════════════════════
// Generic typed accessors (Step 2)
// ═══════════════════════════════════════════════════════════════════════════

// Returns pointer into JSON doc — caller must hold s_mutex
static const char* cfgGetStr_locked(const char *path, const char *def)
{
    JsonVariant v = s_doc[path];
    if (v.is<const char*>()) {
        const char *s = v.as<const char*>();
        return s ? s : def;
    }
    return def;
}

char* cfgGetStrAlloc(const char *path, const char *def)
{
    PThreadGuard guard(s_mutex);
    const char *value = cfgGetStr_locked(path, def);
    return value ? strdup(value) : nullptr;
}

void cfgSetStr(const char *path, const char *value)
{
    PThreadGuard guard(s_mutex);
    s_doc[path] = value;
    s_dirty = true;
}

uint16_t cfgGetU16(const char *path, uint16_t def)
{
    PThreadGuard guard(s_mutex);
    JsonVariant v = s_doc[path];
    return v.isNull() ? def : v.as<uint16_t>();
}

void cfgSetU16(const char *path, uint16_t value)
{
    PThreadGuard guard(s_mutex);
    s_doc[path] = value;
    s_dirty = true;
}

bool cfgGetBool(const char *path, bool def)
{
    PThreadGuard guard(s_mutex);
    JsonVariant v = s_doc[path];
    if (v.isNull()) return def;
    if (v.is<bool>()) return v.as<bool>();
    return v.as<uint16_t>() != 0;
}

void cfgSetBool(const char *path, bool value)
{
    PThreadGuard guard(s_mutex);
    s_doc[path] = value;
    s_dirty = true;
}

uint64_t cfgGetU64(const char *path, uint64_t def)
{
    PThreadGuard guard(s_mutex);
    JsonVariant v = s_doc[path];
    return v.isNull() ? def : v.as<uint64_t>();
}

void cfgSetU64(const char *path, uint64_t value)
{
    PThreadGuard guard(s_mutex);
    s_doc[path] = value;
    s_dirty = true;
}

uint64_t getBestDiff()
{
    return cfgGetU64(NVS_CONFIG_BEST_DIFF, 0);
}

void setBestDiff(uint64_t value)
{
    cfgSetU64(NVS_CONFIG_BEST_DIFF, value);
    flush();
}

uint32_t getTotalFoundBlocks()
{
    return (uint32_t) cfgGetU64(NVS_TOTAL_FOUND_BLOCKS, 0);
}

void setTotalFoundBlocks(uint32_t value)
{
    cfgSetU64(NVS_TOTAL_FOUND_BLOCKS, (uint64_t) value);
    flush();
}

// ═══════════════════════════════════════════════════════════════════════════
// Legacy migrate_config() — now just calls init()
// ═══════════════════════════════════════════════════════════════════════════

void migrate_config()
{
    init();
}

} // namespace Config
