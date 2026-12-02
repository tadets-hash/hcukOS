// hcukOS beta2 - custom LCD boot splash images
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_splash.h"
#include "hc_guard.h"

#include <string.h>

#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "nvs.h"

#include "nvs_config.h"

static const char *TAG = "hc_splash";

namespace hc {

static const uint32_t MAGIC = 0x50534348; // 'HCSP'
static const uint32_t FORMAT_RGB565_BE = 1;

struct SplashHdr {
    uint32_t magic;
    uint32_t version;
    uint16_t w;
    uint16_t h;
    uint32_t format;
    uint32_t dataLen;
    uint32_t crc;
    uint32_t reserved[2];
};
static_assert(sizeof(SplashHdr) == SPLASH_HDR, "splash header size");

static int s_supported = -1;
static lv_img_dsc_t s_dsc;
static uint8_t *s_buf = nullptr;
static int s_shown = -1;

static uint32_t slotAddr(int slot)
{
    return SPLASH_BASE + (uint32_t) slot * SPLASH_SLOT_SIZE;
}

bool splashSupported()
{
    if (s_supported < 0) {
        uint32_t size = 0;
        esp_flash_get_size(esp_flash_default_chip, &size);
        uint32_t end = SPLASH_BASE + SPLASH_MAX * SPLASH_SLOT_SIZE;
        s_supported = (size >= end) ? 1 : 0;
        if (!s_supported) ESP_LOGW(TAG, "flash too small (%lu bytes), custom splash disabled", (unsigned long) size);
    }
    return s_supported == 1;
}

static bool readHdr(int slot, SplashHdr &h)
{
    if (slot < 0 || slot >= SPLASH_MAX || !splashSupported()) return false;
    if (esp_flash_read(esp_flash_default_chip, &h, slotAddr(slot), sizeof(h)) != ESP_OK) return false;
    return h.magic == MAGIC && h.version == 1 && h.w == SPLASH_W && h.h == SPLASH_H && h.format == FORMAT_RGB565_BE &&
           h.dataLen == SPLASH_BYTES;
}

bool splashValid(int slot)
{
    SplashHdr h;
    return readHdr(slot, h);
}

int splashCount()
{
    int n = 0;
    for (int i = 0; i < SPLASH_MAX; i++) n += splashValid(i) ? 1 : 0;
    return n;
}

int splashMode()
{
    return Config::cfgGetU16("hc_spl_mode", SPLASH_DEFAULT) % 3;
}

int splashFixedSlot()
{
    int s = Config::cfgGetU16("hc_spl_fix", 0);
    return (s >= 0 && s < SPLASH_MAX) ? s : 0;
}

void splashSetMode(int mode, int fixedSlot)
{
    if (mode < 0 || mode > 2) mode = 0;
    if (fixedSlot < 0 || fixedSlot >= SPLASH_MAX) fixedSlot = 0;
    Config::cfgSetU16("hc_spl_mode", (uint16_t) mode);
    Config::cfgSetU16("hc_spl_fix", (uint16_t) fixedSlot);
}

static uint8_t nextBootCounter()
{
    // tiny separate NVS namespace: one byte per boot
    nvs_handle_t h;
    uint8_t n = 0;
    if (nvs_open("hcsplash", NVS_READWRITE, &h) == ESP_OK) {
        nvs_get_u8(h, "boot", &n);
        nvs_set_u8(h, "boot", (uint8_t) (n + 1));
        nvs_commit(h);
        nvs_close(h);
    }
    return n;
}

void splashPreload()
{
    // safe mode: always the stock splash (nothing read from the splash area)
    if (safeMode()) {
        ESP_LOGW(TAG, "safe mode: custom boot splash skipped");
        return;
    }
    int mode = splashMode();
    if (mode == SPLASH_DEFAULT || !splashSupported()) return;

    int valid[SPLASH_MAX];
    int n = 0;
    for (int i = 0; i < SPLASH_MAX; i++) {
        if (splashValid(i)) valid[n++] = i;
    }
    if (n == 0) return;

    int slot;
    if (mode == SPLASH_FIXED) {
        slot = splashValid(splashFixedSlot()) ? splashFixedSlot() : valid[0];
    } else {
        slot = valid[nextBootCounter() % n];
    }

    SplashHdr hdr;
    if (!readHdr(slot, hdr)) return;
    s_buf = (uint8_t *) heap_caps_malloc(SPLASH_BYTES, MALLOC_CAP_SPIRAM);
    if (!s_buf) {
        ESP_LOGE(TAG, "no memory for splash image");
        return;
    }
    if (esp_flash_read(esp_flash_default_chip, s_buf, slotAddr(slot) + SPLASH_HDR, SPLASH_BYTES) != ESP_OK ||
        esp_rom_crc32_le(0, s_buf, SPLASH_BYTES) != hdr.crc) {
        ESP_LOGE(TAG, "splash image %d corrupt, using default", slot + 1);
        heap_caps_free(s_buf);
        s_buf = nullptr;
        return;
    }
    memset(&s_dsc, 0, sizeof(s_dsc));
    s_dsc.header.always_zero = 0;
    s_dsc.header.w = SPLASH_W;
    s_dsc.header.h = SPLASH_H;
    s_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    s_dsc.data_size = SPLASH_BYTES;
    s_dsc.data = s_buf;
    s_shown = slot;
    ESP_LOGI(TAG, "boot splash: custom image %d of %d", slot + 1, n);
}

const lv_img_dsc_t *splashImage()
{
    return s_buf ? &s_dsc : nullptr;
}

bool splashBegin(int slot)
{
    if (slot < 0 || slot >= SPLASH_MAX || !splashSupported()) return false;
    esp_err_t err = esp_flash_erase_region(esp_flash_default_chip, slotAddr(slot), SPLASH_SLOT_SIZE);
    if (err != ESP_OK) ESP_LOGE(TAG, "erase slot %d failed: %s", slot + 1, esp_err_to_name(err));
    return err == ESP_OK;
}

bool splashWrite(int slot, size_t offset, const uint8_t *data, size_t len, uint32_t &crc)
{
    if (slot < 0 || slot >= SPLASH_MAX || offset + len > SPLASH_BYTES) return false;
    crc = esp_rom_crc32_le(crc, data, len);
    return esp_flash_write(esp_flash_default_chip, data, slotAddr(slot) + SPLASH_HDR + offset, len) == ESP_OK;
}

bool splashFinish(int slot, uint32_t crc)
{
    if (slot < 0 || slot >= SPLASH_MAX) return false;
    SplashHdr h;
    memset(&h, 0xff, sizeof(h));
    h.magic = MAGIC;
    h.version = 1;
    h.w = SPLASH_W;
    h.h = SPLASH_H;
    h.format = FORMAT_RGB565_BE;
    h.dataLen = SPLASH_BYTES;
    h.crc = crc;
    // header last: an interrupted upload leaves an erased (invalid) header
    if (esp_flash_write(esp_flash_default_chip, &h, slotAddr(slot), sizeof(h)) != ESP_OK) return false;
    // verify
    uint8_t *buf = (uint8_t *) heap_caps_malloc(4096, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) return splashValid(slot);
    uint32_t c = 0;
    bool ok = true;
    for (size_t off = 0; off < SPLASH_BYTES && ok; off += 4096) {
        size_t n = SPLASH_BYTES - off < 4096 ? SPLASH_BYTES - off : 4096;
        ok = esp_flash_read(esp_flash_default_chip, buf, slotAddr(slot) + SPLASH_HDR + off, n) == ESP_OK;
        c = esp_rom_crc32_le(c, buf, n);
    }
    free(buf);
    ok = ok && c == crc && splashValid(slot);
    if (!ok) {
        ESP_LOGE(TAG, "splash slot %d verify failed", slot + 1);
        splashDelete(slot);
    }
    return ok;
}

bool splashDelete(int slot)
{
    if (slot < 0 || slot >= SPLASH_MAX || !splashSupported()) return false;
    // erasing the header sector invalidates the image
    return esp_flash_erase_region(esp_flash_default_chip, slotAddr(slot), 0x1000) == ESP_OK;
}

void splashResetAll()
{
    for (int i = 0; i < SPLASH_MAX; i++) {
        if (splashValid(i)) splashDelete(i);
    }
    splashSetMode(SPLASH_DEFAULT, 0);
}

bool splashRead(int slot, size_t offset, uint8_t *dst, size_t len)
{
    if (!splashValid(slot) || offset + len > SPLASH_BYTES) return false;
    return esp_flash_read(esp_flash_default_chip, dst, slotAddr(slot) + SPLASH_HDR + offset, len) == ESP_OK;
}

void splashToJson(JsonObject o)
{
    o["supported"] = splashSupported();
    o["width"] = SPLASH_W;
    o["height"] = SPLASH_H;
    o["format"] = "rgb565be";
    o["bytes"] = (uint32_t) SPLASH_BYTES;
    o["maxImages"] = SPLASH_MAX;
    o["mode"] = splashMode();
    o["fixedSlot"] = splashFixedSlot() + 1;
    o["shownAtBoot"] = s_shown + 1; // 0 = default splash
    JsonArray a = o["slots"].to<JsonArray>();
    for (int i = 0; i < SPLASH_MAX; i++) {
        JsonObject s = a.add<JsonObject>();
        s["slot"] = i + 1;
        s["valid"] = splashValid(i);
    }
}

} // namespace hc
