// hcukOS beta2 - custom LCD boot splash images
// Raw RGB565 (big-endian, same byte order as the theme images) 320x170 frames are stored in the
// unpartitioned flash tail after the coredump partition (0xF30000..0xFB7000 on 16MB flash).
// The partition table is not touched, so OTA from stock / beta1 keeps working and OTA updates
// (app or www) never overwrite the images.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "ArduinoJson.h"
#include "lvgl.h"

namespace hc {

static const int SPLASH_W = 320;
static const int SPLASH_H = 170;
static const int SPLASH_MAX = 5;
static const size_t SPLASH_BYTES = (size_t) SPLASH_W * SPLASH_H * 2; // 108800
static const uint32_t SPLASH_BASE = 0xF30000;
static const uint32_t SPLASH_SLOT_SIZE = 0x1B000; // 27 sectors, header + data
static const uint32_t SPLASH_HDR = 32;

enum SplashMode : uint8_t {
    SPLASH_DEFAULT = 0, // hcukOS brand splash (built into the firmware)
    SPLASH_ROTATE = 1,  // rotate through the uploaded images, one per boot
    SPLASH_FIXED = 2    // always the selected image
};

bool splashSupported();                 // flash size / region check
void splashPreload();                   // call from app_main (internal RAM stack), before the display init
const lv_img_dsc_t *splashImage();      // custom image chosen at boot or nullptr (use the default)
bool splashValid(int slot);             // slot 0..4
int splashCount();

// upload helpers (HTTP handler, internal RAM stack)
bool splashBegin(int slot);             // erases the slot
bool splashWrite(int slot, size_t offset, const uint8_t *data, size_t len, uint32_t &crc);
bool splashFinish(int slot, uint32_t crc);
bool splashDelete(int slot);
void splashResetAll();                  // restore default: delete all + mode default
bool splashRead(int slot, size_t offset, uint8_t *dst, size_t len);

int splashMode();
int splashFixedSlot();
void splashSetMode(int mode, int fixedSlot);
void splashToJson(JsonObject obj);

} // namespace hc
