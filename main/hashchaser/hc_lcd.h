// hcukOS beta4 - LCD runtime state shared by the display driver, the web API and the guard:
// hcukOS screen set (lazily created after WiFi / web / mining are up), its fallback status and
// the "app ready" signal.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include "ArduinoJson.h"

namespace hc {

enum LcdState : uint8_t {
    LCD_WAITING = 0,   // waiting for WiFi + web server + mining before building the screens
    LCD_ACTIVE = 1,    // hcukOS screens built and in use
    LCD_FALLBACK = 2,  // could not be built (or failed before): stock (recoloured) screens only
    LCD_DISABLED = 3,  // switched off on the Splash page: stock (recoloured) screens only
    LCD_SAFE = 4,      // safe mode / display fault: stock screens only
};

void lcdMarkMiningStarted();        // app_main, after the stratum manager + job tasks are started
bool lcdAppReady();                 // WiFi + web server up and mining started >= 15 s ago
// v2.0.0-alpha.4: the screens are built as soon as the web server is up and mining has run for
// 5 s (alpha.3 waited for lcdAppReady, 15 s, and only from the stock mining screen); lcdAppReady()
// still gates the flash reads of the running-LCD images in the service task.
void lcdMarkHashing();              // v2.1: called once live hashrate > 0
bool lcdIsHashing();
bool lcdMiningStarted();
bool lcdBuildReady();
// true when the screens will be built this boot as far as the crash markers can tell (pure read,
// no side effects): used to keep the boot splash up instead of the stock screens meanwhile
bool lcdBuildExpected();
bool lcdScreensEnabled();           // user setting hc_lcd (default on)
void lcdSetScreensEnabled(bool en); // also clears the failure counter
// crash tracking around building the screens (NVS). lcdBuildBegin() returns false when the
// screens must not be built this boot (previous attempts crashed / hung).
bool lcdBuildBegin();
void lcdBuildDone(bool ok, const char *why);
void lcdSetState(int state, const char *why);
int lcdState();
void lcdToJson(JsonObject obj);

} // namespace hc
