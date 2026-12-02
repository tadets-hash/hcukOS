// hcukOS (HashChaser) beta2 - pool slots, pool profiles and schedules stored in the flat JSON config
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ArduinoJson.h"
#include "hc_core.h"

namespace hc {

// Slot 1 = stock primary pool keys, slot 2 = stock fallback pool keys (so they are
// "migrated" automatically and remain editable on the stock Settings page).
// Slots 3..6 are new keys (hc_s3_*). Slot indices in code are 0-based.
struct SlotCfg {
    char *host = nullptr;
    int port = 0;
    char *user = nullptr;
    char *pass = nullptr;
    bool tls = false;
    bool enonceSub = false;
    int protocol = 0; // 0 = SV1, 1 = SV2 (only stock slots 1/2 can be SV2)
    bool enabled = true;
};

void loadSlot(int slot, SlotCfg &out);
// display name of a pool: its name, else its host ("" if empty)
void slotName(int slot, char *buf, size_t len);
// beta2: dedicated backup of a pool (keys hc_b<n>_*); out.enabled = backup toggle
void loadBackup(int slot, SlotCfg &out);
bool backupUsable(int slot);
void freeSlot(SlotCfg &s);
// applies only the fields present in obj; password "" with key "keepPass" ignored
void saveSlot(int slot, JsonObjectConst obj);
void slotToJson(int slot, JsonObject obj, bool includePassword);

enum PoolModeHC : uint8_t {
    MODE_SINGLE = 0,  // pool 1 + backups (stock-like)
    MODE_LOCKED = 1,  // overflow ON: pool 1 locked hashrate + overflow pool 2, each with own backups
    MODE_PERCENT = 2  // overflow OFF: weighted split across pools 1-6 by percentage
};

struct PoolProfile {
    uint8_t mode = MODE_SINGLE;
    float lockGh = 0;          // 0 = auto (stock expected hashrate)
    int8_t primary = 0;
    int8_t pBackups[MAX_BACKUPS] = {1, -1, -1, -1};
    int8_t overflow = 2;
    int8_t oBackups[MAX_BACKUPS] = {-1, -1, -1, -1};
    // beta2 percentage mode: per-pool share (normalised to sum 100 over enabled pools) + on/off
    uint8_t pct[NUM_POOLS] = {100, 0, 0, 0, 0, 0};
    uint8_t onMask = 0x01;
};

struct ScheduleCfg {
    char name[24] = {0};
    bool enabled = false;
    uint8_t days = 0x7f;
    uint16_t start = 0;
    uint16_t end = 0;
    uint16_t freq = 0;   // MHz, 0 = keep base
    uint16_t mv = 0;     // mV, 0 = keep base
    bool hasProfile = true;
    PoolProfile profile;
};

struct HcState {
    bool enabled = false; // hc_en: HashChaser multi-pool manager active
    PoolProfile base;
    ScheduleCfg sched[MAX_SCHEDULES];
    int numSched = 0;
    int recheckMin = RECHECK_DEFAULT_MIN; // hc_rchk: offline / backup recheck interval (minutes)
};

int getRecheckMin();
void setRecheckMin(int m);

bool isEnabled();
void setEnabled(bool en);

void loadState(HcState &st);
bool parseProfile(JsonVariantConst v, PoolProfile &p);
void profileToJson(const PoolProfile &p, JsonObject obj);
void scheduleToJson(const ScheduleCfg &s, JsonObject obj);
bool parseSchedule(JsonVariantConst v, ScheduleCfg &s);

// store (validated) base profile / schedules
void saveBase(const PoolProfile &p);
void saveSchedules(const ScheduleCfg *s, int n);

} // namespace hc
