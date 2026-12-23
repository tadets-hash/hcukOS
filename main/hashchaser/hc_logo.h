// hcukOS beta6 - user logos stored after the splash images in the hc_media region:
//   HOME   = LCD home screen logo box, raw RGB565 big-endian 104x76 (15,808 bytes)
//   HEADER = web dashboard header banner, a PNG / JPEG / WebP / GIF file (<= 30,000 bytes)
// Header (with CRC) is written last so an interrupted upload leaves nothing valid.
// Upload is erase + write + read-back CRC; a failure is reported to the caller, not "ok".
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "ArduinoJson.h"
#include "lvgl.h"
#include "hc_logo_fmt.h"

namespace hc {

static const int LOGO_HOME_W = 104;
static const int LOGO_HOME_H = 76;
static const size_t LOGO_HOME_BYTES = (size_t) LOGO_HOME_W * LOGO_HOME_H * 2;
static const size_t LOGO_HEADER_MAX = 30000;
static const size_t LOGO_SIDEBAR_MAX = 30000;
enum LogoKind { LOGO_HOME = 0, LOGO_HEADER = 1, LOGO_SIDEBAR = 2 };

enum LogoSaveResult {
    LOGO_SAVE_OK = 0,
    LOGO_SAVE_BAD_ARG = 1,
    LOGO_SAVE_NO_FLASH = 2,
    LOGO_SAVE_NOMEM = 3,
    LOGO_SAVE_ERASE = 4,
    LOGO_SAVE_WRITE = 5,
    LOGO_SAVE_VERIFY = 6,
};

// erase + write + read-back CRC. On failure *err (if passed) is a short static string.
int logoSave(int kind, const uint8_t *data, size_t len, const char *mime, const char **err = nullptr);
const char *logoSaveError(int code);
bool logoDelete(int kind);
bool logoValid(int kind);
size_t logoLen(int kind);
bool logoMime(int kind, char *mime, size_t len);
bool logoRead(int kind, size_t offset, uint8_t *dst, size_t len);
uint32_t logoCrc(int kind); // changes when the image changes (web cache key), 0 = none

// LCD: home logo as an LVGL image (service task loads it into PSRAM; two buffers, never freed)
void logoRuntimeService();
void logoRuntimeDirty();
const lv_img_dsc_t *logoHomeImage(); // nullptr = HashChaserUK default
uint32_t logoRuntimeGen();

void logoToJson(JsonObject obj);

} // namespace hc
