// hcukOS beta3 - boot-loop guard, start-up/liveness watchdog, stratum-lock watchdog and recovery
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include "ArduinoJson.h"

namespace hc {

// app_main, right after Config::migrate_config() and before any stratum / HashChaser code:
// - button 1 (GPIO14, not the BOOT button) held at power-up for 3 s: clear hcukOS settings
// - counts early resets; the 3rd one in a row without 60 s of healthy uptime enters safe mode
void guardEarly();
// start the watchdog task (internal RAM stack). beta3: started right after guardEarly(), before
// the board / display init, so a start-up hang anywhere is caught.
void guardStart();

// beta3: start-up stages and task heartbeats watched by the guard task
enum BootStage { BOOT_DISPLAY = 1, BOOT_WEB = 2 };
enum Heartbeat { HB_SYSTEM = 0, HB_LVGL = 1, HB_COUNT = 2 };
void bootMark(int stage);
bool bootReached(int stage);
void heartbeat(int who);
void heartbeatStop(int who);
// display fault: this boot keeps running without a working LCD; the next boot uses the stock
// display theme (cleared by safeClear / recovery)
void displayFault(const char *why);
bool displayFallback();
// display init crash tracking (see hc_guard.cpp); false = skip the display this boot
bool displayInitBegin();
void displayInitDone(bool ok);

int safeReason();      // hc::SafeReason, 0 = normal
bool safeMode();
void safeClear();      // user saved pools/schedules again: leave safe mode
// disable the multi-pool manager and schedules and clear the hcukOS profile/schedule settings
// (pool slots and best-share history are kept). Takes full effect after a restart.
void recoveryClear(uint8_t reason);
void guardToJson(JsonObject obj);

} // namespace hc
