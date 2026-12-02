// hcukOS beta2 - boot-loop guard, stratum-lock watchdog and recovery
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include "ArduinoJson.h"

namespace hc {

// app_main, right after Config::migrate_config() and before any stratum / HashChaser code:
// - button 1 (GPIO14, not the BOOT button) held at power-up for 3 s: clear hcukOS settings
// - counts early resets; the 3rd one in a row without 60 s of healthy uptime enters safe mode
void guardEarly();
// start the watchdog task (internal RAM stack). Call once the display tasks are running.
void guardStart();

int safeReason();      // hc::SafeReason, 0 = normal
bool safeMode();
void safeClear();      // user saved pools/schedules again: leave safe mode
// disable the multi-pool manager and schedules and clear the hcukOS profile/schedule settings
// (pool slots and best-share history are kept). Takes full effect after a restart.
void recoveryClear(uint8_t reason);
void guardToJson(JsonObject obj);

} // namespace hc
