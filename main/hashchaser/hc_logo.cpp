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

static const char *TAG = "hc_logo";

namespace hc {

static const uint32_t LOGO_BASE = 0xFB7000; // right after the 5 splash slots (0xF30000 + 5 * 0x1B000)
static const uint32_t HOME_SIZE = 0x5000;   // 5 sectors
static const uint32_t HEADER_SIZE = 0x8000; // 8 sectors
static const uint32_t LMAGIC = 0x474C4348;  // 'HCLG'

struct LogoHdr {
    uint32_t magic;
    uint32_t version;
    uint32_t kind;
    uint32_t len;
    uint32_t crc;
    char mime[16];
    uint32_t reserved[3];
};
static_assert(sizeof(LogoHdr) == 48, "logo header size");
static const uint32_t HDR = 48;

static uint32_t base(int kind) { return kind == LOGO_HOME ? LOGO_BASE : LOGO_BASE + HOME_SIZE; }
static uint32_t area(int kind) { return kind == LOGO_HOME ? HOME_SIZE : HEADER_SIZE; }
static size_t maxLen(int kind) { return kind == LOGO_HOME ? LOGO_HOME_BYTES : LOGO_HEADER_MAX; }

static bool readHdr(int kind, LogoHdr &h)
{
    if ((kind != LOGO_HOME && kind != LOGO_HEADER) || !splashSupported()) return false;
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
    if ((kind != LOGO_HOME && kind != LOGO_HEADER) || !splashSupported()) return false;
    bool ok = esp_flash_erase_region(esp_flash_default_chip, base(kind), 0x1000) == ESP_OK; // header sector
    if (kind == LOGO_HOME) logoRuntimeDirty();
    return ok;
}

bool logoSave(int kind, const uint8_t *data, size_t len, const char *mime)
{
    if ((kind != LOGO_HOME && kind != LOGO_HEADER) || !splashSupported() || !data || len == 0 || len > maxLen(kind)) return false;
    if (kind == LOGO_HOME && len != LOGO_HOME_BYTES) return false;
    uint8_t *bounce = (uint8_t *) heap_caps_malloc(4096, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!bounce) return false;
    bool ok = esp_flash_erase_region(esp_flash_default_chip, base(kind), area(kind)) == ESP_OK;
    uint32_t crc = 0;
    for (size_t off = 0; ok && off < len; off += 4096) {
        size_t n = len - off < 4096 ? len - off : 4096;
        memcpy(bounce, data + off, n);
        crc = esp_rom_crc32_le(crc, bounce, n);
        ok = esp_flash_write(esp_flash_default_chip, bounce, base(kind) + HDR + off, n) == ESP_OK;
    }
    if (ok) {
        LogoHdr h;
        memset(&h, 0xff, sizeof(h));
        h.magic = LMAGIC;
        h.version = 1;
        h.kind = (uint32_t) kind;
        h.len = (uint32_t) len;
        h.crc = crc;
        memset(h.mime, 0, sizeof(h.mime));
        snprintf(h.mime, sizeof(h.mime), "%s", mime ? mime : "");
        ok = esp_flash_write(esp_flash_default_chip, &h, base(kind), sizeof(h)) == ESP_OK; // last
    }
    // verify
    uint32_t c = 0;
    for (size_t off = 0; ok && off < len; off += 4096) {
        size_t n = len - off < 4096 ? len - off : 4096;
        ok = esp_flash_read(esp_flash_default_chip, bounce, base(kind) + HDR + off, n) == ESP_OK;
        c = esp_rom_crc32_le(c, bounce, n);
    }
    heap_caps_free(bounce);
    ok = ok && c == crc && logoValid(kind);
    if (!ok) {
        ESP_LOGE(TAG, "logo %d save failed", kind);
        logoDelete(kind);
    } else if (kind == LOGO_HOME) {
        logoRuntimeDirty();
    }
    return ok;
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
}

} // namespace hc
