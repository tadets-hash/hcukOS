// HashChaser (hcukOS beta2) - schedules, per-pool failover supervision and best-share history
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

void bestRecord(int pool, double diff);   // hot path, RAM only
void bestReset();                         // explicit reset (all windows incl. all-time)
void bestToJson(JsonObject obj);
void statusToJson(JsonObject obj);

const char *activeScheduleName();         // "" when no schedule is active
int activeScheduleIndex();

} // namespace hc
