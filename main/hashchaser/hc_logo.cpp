// hcukOS beta6 - user logos (LCD home box, web header). See hc_logo.h
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_logo.h"
#include "hc_guard.h"

#include <string.h>

#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"

#include "hc_splash.h"
#include "nvs_config.h"

static const char *TAG = "hc_logo";

namespace hc {

static const uint32_t HDR = LOGO_HDR_SIZE;
static const uint32_t LMAGIC = LOGO_MAGIC;

static uint32_t base(int kind) { return logoAreaBase(kind); }
static uint32_t area(int kind) { return logoAreaSize(kind); }
static size_t maxLen(int kind) { return kind == LOGO_HOME ? LOGO_HOME_BYTES : (kind == LOGO_SIDEBAR ? LOGO_SIDEBAR_MAX : LOGO_HEADER_MAX); }
static bool validKind(int kind) { return kind == LOGO_HOME || kind == LOGO_HEADER || kind == LOGO_SIDEBAR; }

static bool s_sidebarMigChecked = false;

static void maybeMigrateLegacySidebar()
{
    if (s_sidebarMigChecked || !splashSupported()) return;
    s_sidebarMigChecked = true;
    // If the new non-overlapping slot (0xFDC000) already has a valid sidebar emblem, do nothing.
    LogoHdr cur{};
    if (esp_flash_read(esp_flash_default_chip, &cur, LOGO_SIDEBAR_BASE, sizeof(cur)) == ESP_OK &&
        cur.magic == LMAGIC && cur.version == 1 && cur.kind == LOGO_SIDEBAR &&
        cur.len > 0 && cur.len <= LOGO_SIDEBAR_MAX) {
        return;
    }
    // Check legacy rc3 address (0xFCC000) read-only: only migrate if magic, header AND payload CRC32 match!
    // Never erase or write 0xFCC000 (that sector belongs to CFG_FLASH_A).
    LogoHdr leg{};
    if (esp_flash_read(esp_flash_default_chip, &leg, HC_LEGACY_RC3_SIDEBAR_BASE, sizeof(leg)) != ESP_OK) return;
    if (leg.magic != LMAGIC || leg.version != 1 || leg.kind != LOGO_SIDEBAR ||
        leg.len == 0 || leg.len > LOGO_SIDEBAR_MAX) {
        return;
    }
    uint8_t *buf = (uint8_t *) heap_caps_malloc(leg.len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) buf = (uint8_t *) heap_caps_malloc(leg.len, MALLOC_CAP_8BIT);
    if (!buf) return;
    bool ok = esp_flash_read(esp_flash_default_chip, buf, HC_LEGACY_RC3_SIDEBAR_BASE + HDR, leg.len) == ESP_OK;
    if (ok && esp_rom_crc32_le(0, buf, leg.len) == leg.crc) {
        leg.mime[sizeof(leg.mime) - 1] = 0;
        if (logoSave(LOGO_SIDEBAR, buf, leg.len, leg.mime[0] ? leg.mime : "image/png", nullptr) == LOGO_SAVE_OK) {
            ESP_LOGI(TAG, "migrated legacy rc3 sidebar emblem (%u bytes) to 0x%06x", (unsigned) leg.len, (unsigned) LOGO_SIDEBAR_BASE);
        }
    }
    free(buf);
}

static bool readHdr(int kind, LogoHdr &h)
{
    if (!validKind(kind) || !splashSupported()) return false;
    if (kind == LOGO_SIDEBAR) maybeMigrateLegacySidebar();
    if (esp_flash_read(esp_flash_default_chip, &h, base(kind), sizeof(h)) != ESP_OK) return false;
    if (h.magic != LMAGIC || h.version != 1 || h.kind != (uint32_t) kind || h.len == 0 || h.len > maxLen(kind)) return false;
    if (kind == LOGO_HOME && h.len != LOGO_HOME_BYTES) return false;
    return true;
}

bool logoValid(int kind)
{
    LogoHdr h;
    return readHdr(kind, h);
}
size_t logoLen(int kind)
{
    LogoHdr h;
    return readHdr(kind, h) ? h.len : 0;
}
uint32_t logoCrc(int kind)
{
    LogoHdr h;
    return readHdr(kind, h) ? h.crc : 0;
}
bool logoMime(int kind, char *mime, size_t len)
{
    LogoHdr h;
    if (!readHdr(kind, h) || !len) return false;
    h.mime[sizeof(h.mime) - 1] = 0;
    snprintf(mime, len, "%s", h.mime);
    return true;
}
bool logoRead(int kind, size_t offset, uint8_t *dst, size_t len)
{
    LogoHdr h;
    if (!readHdr(kind, h) || offset + len > h.len) return false;
    return esp_flash_read(esp_flash_default_chip, dst, base(kind) + HDR + offset, len) == ESP_OK;
}

bool logoDelete(int kind)
{
    if (!validKind(kind) || !splashSupported()) return false;
    bool ok = esp_flash_erase_region(esp_flash_default_chip, base(kind), 0x1000) == ESP_OK; // header sector
    if (kind == LOGO_HOME) logoRuntimeDirty();
    return ok;
}

const char *logoSaveError(int code)
{
    switch (code) {
    case LOGO_SAVE_OK: return "ok";
    case LOGO_SAVE_BAD_ARG: return "invalid logo";
    case LOGO_SAVE_NO_FLASH: return "flash too small for custom logos";
    case LOGO_SAVE_NOMEM: return "out of memory";
    case LOGO_SAVE_ERASE: return "flash erase failed";
    case LOGO_SAVE_WRITE: return "flash write failed";
    case LOGO_SAVE_VERIFY: return "flash verify failed (read-back or CRC mismatch)";
    default: return "save failed";
    }
}

int logoSave(int kind, const uint8_t *data, size_t len, const char *mime, const char **err)
{
    if (err) *err = nullptr;
    auto fail = [&](int code) {
        if (err) *err = logoSaveError(code);
        return code;
    };
    if (!validKind(kind) || !data || len == 0 || len > maxLen(kind))
        return fail(LOGO_SAVE_BAD_ARG);
    if (kind == LOGO_HOME && len != LOGO_HOME_BYTES) return fail(LOGO_SAVE_BAD_ARG);
    if (!splashSupported()) return fail(LOGO_SAVE_NO_FLASH);

    uint8_t *bounce = (uint8_t *) heap_caps_malloc(4096, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!bounce) return fail(LOGO_SAVE_NOMEM);

    const uint32_t b = base(kind);
    int rc = logoCommitAndVerify(
        bounce, 4096, data, len, kind, mime,
        [](uint32_t c, const uint8_t *p, size_t n) { return esp_rom_crc32_le(c, p, n); },
        [b](uint32_t off, uint32_t sz) {
            return esp_flash_erase_region(esp_flash_default_chip, b + off, sz) == ESP_OK;
        },
        [b](uint32_t off, const uint8_t *p, size_t n) {
            return esp_flash_write(esp_flash_default_chip, p, b + off, n) == ESP_OK;
        },
        [b](uint32_t off, uint8_t *p, size_t n) {
            return esp_flash_read(esp_flash_default_chip, p, b + off, n) == ESP_OK;
        });

    heap_caps_free(bounce);

    int code = LOGO_SAVE_OK;
    if (rc == -1) code = LOGO_SAVE_BAD_ARG;
    else if (rc == -2) code = LOGO_SAVE_ERASE;
    else if (rc == -3) code = LOGO_SAVE_WRITE;
    else if (rc == -4) code = LOGO_SAVE_VERIFY;
    else if (rc != 0) code = LOGO_SAVE_VERIFY;

    if (code == LOGO_SAVE_OK && !logoValid(kind)) code = LOGO_SAVE_VERIFY;

    if (code != LOGO_SAVE_OK) {
        ESP_LOGE(TAG, "logo %d save failed: %s", kind, logoSaveError(code));
        logoDelete(kind);
        if (err) *err = logoSaveError(code);
        return code;
    }
    if (kind == LOGO_HOME) logoRuntimeDirty();
    return LOGO_SAVE_OK;
}

// ------------------------------------------------------------------ LCD runtime image
static volatile bool s_dirty = true;
static volatile uint32_t s_gen = 0;
static volatile int s_cur = -1; // -1 = default
static uint8_t *s_buf[2] = {nullptr, nullptr};
static lv_img_dsc_t s_dsc[2];

void logoRuntimeDirty() { s_dirty = true; }

void logoRuntimeService()
{
    if (!s_dirty) return;
    s_dirty = false;
    LogoHdr h;
    if (safeMode() || !readHdr(LOGO_HOME, h)) {
        if (s_cur != -1) {
            s_cur = -1;
            s_gen++;
        }
        return;
    }
    int next = s_cur == 0 ? 1 : 0;
    if (!s_buf[next]) s_buf[next] = (uint8_t *) heap_caps_malloc(LOGO_HOME_BYTES, MALLOC_CAP_SPIRAM);
    if (!s_buf[next]) {
        ESP_LOGE(TAG, "no PSRAM for the home logo");
        return;
    }
    if (esp_flash_read(esp_flash_default_chip, s_buf[next], base(LOGO_HOME) + HDR, LOGO_HOME_BYTES) != ESP_OK ||
        esp_rom_crc32_le(0, s_buf[next], LOGO_HOME_BYTES) != h.crc) {
        ESP_LOGW(TAG, "home logo unreadable, using the default");
        s_cur = -1;
        s_gen++;
        return;
    }
    memset(&s_dsc[next], 0, sizeof(lv_img_dsc_t));
    s_dsc[next].header.w = LOGO_HOME_W;
    s_dsc[next].header.h = LOGO_HOME_H;
    s_dsc[next].header.cf = LV_IMG_CF_TRUE_COLOR;
    s_dsc[next].data_size = (uint32_t) LOGO_HOME_BYTES;
    s_dsc[next].data = s_buf[next];
    s_cur = next;
    s_gen++;
    ESP_LOGI(TAG, "home logo loaded");
}

const lv_img_dsc_t *logoHomeImage()
{
    int c = s_cur;
    return c >= 0 ? &s_dsc[c] : nullptr;
}
uint32_t logoRuntimeGen() { return s_gen; }

void logoToJson(JsonObject o)
{
    o["supported"] = splashSupported();
    o["homeW"] = LOGO_HOME_W;
    o["homeH"] = LOGO_HOME_H;
    o["homeBytes"] = (uint32_t) LOGO_HOME_BYTES;
    o["headerMaxBytes"] = (uint32_t) LOGO_HEADER_MAX;
    o["homeCustom"] = logoValid(LOGO_HOME);
    o["homeLoaded"] = s_cur >= 0;
    o["headerCustom"] = logoValid(LOGO_HEADER);
    o["headerKey"] = logoCrc(LOGO_HEADER);
    o["headerHidden"] = Config::cfgGetU16("hc_hdrhide", 0) != 0; // rc8
    o["sidebarMaxBytes"] = (uint32_t) LOGO_SIDEBAR_MAX;
    o["sidebarCustom"] = logoValid(LOGO_SIDEBAR);
    o["sidebarKey"] = logoCrc(LOGO_SIDEBAR);
}

} // namespace hc
