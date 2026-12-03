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

// ---- beta4: uploaded images on the running LCD (not only at boot)
enum SplashRun : uint8_t {
    RUN_OFF = 0,    // boot splash only
    RUN_CYCLE = 1,  // an image screen in the button-1 screen cycle (rotates while shown)
    RUN_IDLE = 2    // as RUN_CYCLE + slideshow after the home screen was left alone for a while
};
static const int SPLASH_THUMB_W = 100;
static const int SPLASH_THUMB_H = 53;
int splashRunMode();                    // hc_spl_run (default RUN_CYCLE)
int splashRunSeconds();                 // hc_spl_sec, seconds per image (3..600, default 10)
int splashIdleSeconds();                // hc_spl_idle, home screen idle time before the slideshow (default 60)
bool splashLogoTile();                  // hc_spl_logo: show the images in the home screen logo tile
void splashSetRunning(int run, int seconds, int idleSeconds, int logoTile);
void splashRuntimeDirty();              // images or settings changed: reload in the background
// hashchaser service task (internal RAM stack): (re)loads the images into PSRAM when dirty.
// Buffers are allocated once and never freed, so the display may keep pointers to them.
void splashRuntimeService();
int splashRuntimeCount();               // images ready for the running LCD
const lv_img_dsc_t *splashRuntimeImage(int idx);
const lv_img_dsc_t *splashRuntimeThumb(int idx);
uint32_t splashRuntimeGen();            // changes whenever the set above changes
// beta6: "Apply to running screen": reload now and show image `slot` (0..4, -1 = first) on the Image
// screen and in the logo tile immediately (no reboot, no screen switch)
void splashApply(int slot);
uint32_t splashApplySeq();
int splashApplyIndex();                 // runtime index of the requested image (0 when unknown)

} // namespace hc
