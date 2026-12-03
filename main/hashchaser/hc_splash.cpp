// hcukOS beta2 - custom LCD boot splash images
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_splash.h"
#include "hc_logo_fmt.h"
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
        // splash slots + home logo + header logo (0xF30000 .. 0xFC4000)
        uint32_t end = LOGO_FLASH_END;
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
    splashRuntimeDirty();
}

bool splashRead(int slot, size_t offset, uint8_t *dst, size_t len)
{
    if (!splashValid(slot) || offset + len > SPLASH_BYTES) return false;
    return esp_flash_read(esp_flash_default_chip, dst, slotAddr(slot) + SPLASH_HDR + offset, len) == ESP_OK;
}

// ---------------------------------------------------------------------------------------------
// beta4: running-LCD images

int splashRunMode()
{
    return Config::cfgGetU16("hc_spl_run", RUN_CYCLE) % 3;
}

int splashRunSeconds()
{
    int s = Config::cfgGetU16("hc_spl_sec", 10);
    return s < 3 ? 3 : (s > 600 ? 600 : s);
}

int splashIdleSeconds()
{
    int s = Config::cfgGetU16("hc_spl_idle", 60);
    return s < 10 ? 10 : (s > 3600 ? 3600 : s);
}

bool splashLogoTile()
{
    return Config::cfgGetU16("hc_spl_logo", 1) != 0;
}

void splashSetRunning(int run, int seconds, int idleSeconds, int logoTile)
{
    if (run >= 0) Config::cfgSetU16("hc_spl_run", (uint16_t) (run % 3));
    if (seconds > 0) Config::cfgSetU16("hc_spl_sec", (uint16_t) (seconds < 3 ? 3 : (seconds > 600 ? 600 : seconds)));
    if (idleSeconds > 0)
        Config::cfgSetU16("hc_spl_idle", (uint16_t) (idleSeconds < 10 ? 10 : (idleSeconds > 3600 ? 3600 : idleSeconds)));
    if (logoTile >= 0) Config::cfgSetU16("hc_spl_logo", logoTile ? 1 : 0);
    splashRuntimeDirty();
}

static volatile bool s_rtDirty = true;
static volatile int s_rtCount = 0;
static volatile uint32_t s_rtGen = 0;
static uint8_t *s_rtBuf[SPLASH_MAX] = {};
static uint8_t *s_rtThumbBuf[SPLASH_MAX] = {};
static lv_img_dsc_t s_rtDsc[SPLASH_MAX];
static lv_img_dsc_t s_rtThumbDsc[SPLASH_MAX];

void splashRuntimeDirty()
{
    s_rtDirty = true;
}

static void makeDsc(lv_img_dsc_t &d, uint8_t *buf, int w, int h)
{
    memset(&d, 0, sizeof(d));
    d.header.always_zero = 0;
    d.header.w = w;
    d.header.h = h;
    d.header.cf = LV_IMG_CF_TRUE_COLOR;
    d.data_size = (uint32_t) w * h * 2;
    d.data = buf;
}

// box-filtered downscale of a big-endian RGB565 frame
static void makeThumb(const uint8_t *src, uint8_t *dst)
{
    for (int ty = 0; ty < SPLASH_THUMB_H; ty++) {
        int y0 = ty * SPLASH_H / SPLASH_THUMB_H, y1 = (ty + 1) * SPLASH_H / SPLASH_THUMB_H;
        if (y1 <= y0) y1 = y0 + 1;
        for (int tx = 0; tx < SPLASH_THUMB_W; tx++) {
            int x0 = tx * SPLASH_W / SPLASH_THUMB_W, x1 = (tx + 1) * SPLASH_W / SPLASH_THUMB_W;
            if (x1 <= x0) x1 = x0 + 1;
            uint32_t r = 0, g = 0, b = 0, n = 0;
            for (int y = y0; y < y1; y++) {
                const uint8_t *p = src + ((size_t) y * SPLASH_W + x0) * 2;
                for (int x = x0; x < x1; x++, p += 2) {
                    uint16_t v = (uint16_t) ((p[0] << 8) | p[1]);
                    r += v >> 11;
                    g += (v >> 5) & 0x3f;
                    b += v & 0x1f;
                    n++;
                }
            }
            uint16_t v = (uint16_t) (((r / n) << 11) | ((g / n) << 5) | (b / n));
            uint8_t *q = dst + ((size_t) ty * SPLASH_THUMB_W + tx) * 2;
            q[0] = (uint8_t) (v >> 8);
            q[1] = (uint8_t) (v & 0xff);
        }
    }
}

void splashRuntimeService()
{
    if (!s_rtDirty) return;
    s_rtDirty = false;
    if (safeMode() || !splashSupported() || (splashRunMode() == RUN_OFF && !splashLogoTile())) {
        if (s_rtCount) {
            s_rtCount = 0;
            s_rtGen++;
        }
        return;
    }
    // hide the set while it is rebuilt (the display keeps showing what it has; buffers stay valid)
    s_rtCount = 0;
    s_rtGen++;
    uint8_t *stage = (uint8_t *) heap_caps_malloc(SPLASH_BYTES, MALLOC_CAP_SPIRAM);
    if (!stage) {
        ESP_LOGE(TAG, "no PSRAM for the running-LCD images");
        return;
    }
    int n = 0;
    for (int slot = 0; slot < SPLASH_MAX; slot++) {
        SplashHdr hdr;
        if (!readHdr(slot, hdr)) continue;
        if (esp_flash_read(esp_flash_default_chip, stage, slotAddr(slot) + SPLASH_HDR, SPLASH_BYTES) != ESP_OK ||
            esp_rom_crc32_le(0, stage, SPLASH_BYTES) != hdr.crc) {
            ESP_LOGW(TAG, "image %d unreadable, not shown on the running LCD", slot + 1);
            continue;
        }
        if (!s_rtBuf[n]) s_rtBuf[n] = (uint8_t *) heap_caps_malloc(SPLASH_BYTES, MALLOC_CAP_SPIRAM);
        if (!s_rtThumbBuf[n])
            s_rtThumbBuf[n] = (uint8_t *) heap_caps_malloc((size_t) SPLASH_THUMB_W * SPLASH_THUMB_H * 2, MALLOC_CAP_SPIRAM);
        if (!s_rtBuf[n] || !s_rtThumbBuf[n]) break;
        memcpy(s_rtBuf[n], stage, SPLASH_BYTES);
        makeThumb(stage, s_rtThumbBuf[n]);
        makeDsc(s_rtDsc[n], s_rtBuf[n], SPLASH_W, SPLASH_H);
        makeDsc(s_rtThumbDsc[n], s_rtThumbBuf[n], SPLASH_THUMB_W, SPLASH_THUMB_H);
        n++;
    }
    heap_caps_free(stage);
    s_rtCount = n;
    s_rtGen++;
    ESP_LOGI(TAG, "running LCD: %d image(s) loaded", n);
}

int splashRuntimeCount()
{
    return s_rtCount;
}

const lv_img_dsc_t *splashRuntimeImage(int idx)
{
    return (idx >= 0 && idx < s_rtCount) ? &s_rtDsc[idx] : nullptr;
}

const lv_img_dsc_t *splashRuntimeThumb(int idx)
{
    return (idx >= 0 && idx < s_rtCount) ? &s_rtThumbDsc[idx] : nullptr;
}

uint32_t splashRuntimeGen()
{
    return s_rtGen;
}

static volatile uint32_t s_applySeq = 0;
static volatile int s_applySlot = -1;

void splashApply(int slot)
{
    s_applySlot = (slot >= 0 && slot < SPLASH_MAX) ? slot : -1;
    s_rtDirty = true;
    s_applySeq++;
}
uint32_t splashApplySeq() { return s_applySeq; }
int splashApplyIndex()
{
    int target = s_applySlot, idx = 0;
    if (target < 0) return 0;
    for (int i = 0; i < target && i < SPLASH_MAX; i++) idx += splashValid(i) ? 1 : 0;
    return idx;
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
    JsonObject r = o["running"].to<JsonObject>();
    r["mode"] = splashRunMode();
    r["seconds"] = splashRunSeconds();
    r["idleSeconds"] = splashIdleSeconds();
    r["logoTile"] = splashLogoTile();
    r["loaded"] = splashRuntimeCount();
    JsonArray a = o["slots"].to<JsonArray>();
    for (int i = 0; i < SPLASH_MAX; i++) {
        JsonObject s = a.add<JsonObject>();
        s["slot"] = i + 1;
        s["valid"] = splashValid(i);
    }
}

} // namespace hc
