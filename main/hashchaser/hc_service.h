// HashChaser (hcukOS beta3) - schedules, per-pool failover supervision and best-share history
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include "ArduinoJson.h"

class StratumManagerHC;

namespace hc {

void serviceInit();                       // call early at boot (loads best-share history)
void serviceSetManager(StratumManagerHC *mgr);
void serviceStart();                      // starts the background task (internal RAM stack)
void serviceReload();                     // re-read schedules/base profile from the config

void bestRecord(int pool, double diff, double netDiff = 0); // hot path, RAM only (beta5: + alerts)
void bestResetTop(); // alpha.3: Top Shares + session best only (period cards, daily history, Blocks Found, all-time stay)
void bestReset(bool includeAllTime = false); // beta6: windows + top table; the all-time best is kept unless asked
void bestToJson(JsonObject obj);
// LCD: best share of the last day, week, month, year and all time (index 0..4)
struct BestLcd { double diff[5]; uint32_t ts[5]; uint8_t pool[5]; uint8_t slot[5]; bool timeValid; };
void bestSnapshot(BestLcd &out);
void statusToJson(JsonObject obj);

// v2: save best-share + long history now (restart paths); waits up to timeoutMs
bool serviceFlushAll(int timeoutMs);

const char *activeScheduleName();         // "" when no schedule is active
int activeScheduleIndex();
int activePerfIndex();            // item 12a: -1 when no hashing-profile schedule is active

} // namespace hc
