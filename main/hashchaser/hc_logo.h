// hcukOS beta6 - user logos stored in the unpartitioned flash tail after the splash images:
//   HOME   = LCD home screen logo box, raw RGB565 big-endian 104x76 (15,808 bytes)
//   HEADER = web dashboard header banner, a PNG / JPEG / WebP / SVG file (<= 30,000 bytes)
// Same approach as the splash images: the partition table is not touched, OTA never overwrites them,
// the header (with CRC) is written last so an interrupted upload leaves nothing valid.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "ArduinoJson.h"
#include "lvgl.h"

namespace hc {

static const int LOGO_HOME_W = 104;
static const int LOGO_HOME_H = 76;
static const size_t LOGO_HOME_BYTES = (size_t) LOGO_HOME_W * LOGO_HOME_H * 2;
static const size_t LOGO_HEADER_MAX = 30000;
enum LogoKind { LOGO_HOME = 0, LOGO_HEADER = 1 };

bool logoSave(int kind, const uint8_t *data, size_t len, const char *mime); // erase + write + verify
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
