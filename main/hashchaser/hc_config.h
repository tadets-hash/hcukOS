// hcukOS (HashChaser) beta3 - pool slots, pool profiles and schedules stored in the flat JSON config
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ArduinoJson.h"
#include "hc_core.h"
#include "hc_profile.h"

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
    int protocol = 0; // 0 = SV1, 1 = SV2 (rc6: every slot and every backup, stored independently)
    // rc6 (X-03): per-endpoint SV2 options. Slots 1/2 use the stock keys (sv2_auth_pk / fbsv2_authpk ...).
    char *sv2Auth = nullptr;   // authority public key (base58), "" = do not verify
    int sv2Channel = 0;        // 0 = extended, 1 = standard (firmware opens extended channels only)
    bool sv2RequireAuth = false;
    bool enabled = true;
    uint32_t suggestDiff = 0; // rc.2 (item 17): per-pool mining.suggest_difficulty, 0 = the global Settings value
};

void loadSlot(int slot, SlotCfg &out);
// beta6: manual coin of a pool (CoinId, 0 = Auto) - key hc_s<n>_coin
int slotCoin(int slot);
// display name of a pool: its name, else its host ("" if empty)
void slotName(int slot, char *buf, size_t len);
// beta2: dedicated backup of a pool (keys hc_b<n>_*); out.enabled = backup toggle
void loadBackup(int slot, SlotCfg &out);
bool backupUsable(int slot);
void freeSlot(SlotCfg &s);
// rc6 (X-03): SV2 options of a slot (backup = false) or of its dedicated backup (backup = true)
void loadSv2Opts(int slot, bool backup, SlotCfg &out);
// applies only the fields present in obj; password "" with key "keepPass" ignored
void saveSlot(int slot, JsonObjectConst obj);
void slotToJson(int slot, JsonObject obj, bool includePassword);

// beta3: one pool mode only - weighted split across pools 1-6 by percentage. Each pool has
// its own dedicated backup; a pool with neither reachable is taken out and its share is
// redistributed to the live pools. (The beta1/beta2 locked + overflow mode was removed.)
// (struct PoolProfile, parseProfile, profileToJson: hc_profile.h)

struct ScheduleCfg {
    char name[24] = {0};
    bool enabled = false;
    uint8_t days = 0x7f;
    uint16_t start = 0;
    uint16_t end = 0;
    uint16_t freq = 0;   // MHz, 0 = keep base
    uint16_t mv = 0;     // mV, 0 = keep base
    bool pause = false;  // v2: stop hashing (ASICs off) while this schedule is active
    bool hasProfile = true;
    PoolProfile profile;
};

// v2 final (item 12a): separate hashing-profile / pause schedules (frequency, core voltage, pause), up to 4,
// running side by side with the 8 pool-split schedules.
static const int MAX_PERF_SCHEDULES = 4;
struct PerfCfg {
    char name[24] = {0};
    bool enabled = false;
    uint8_t days = 0x7f;
    uint16_t start = 0;
    uint16_t end = 0;
    uint16_t freq = 0;
    uint16_t mv = 0;
    bool pause = false;
};

struct HcState {
    bool enabled = false; // hc_en: HashChaser multi-pool manager active
    PoolProfile base;
    ScheduleCfg sched[MAX_SCHEDULES];
    int numSched = 0;
    PerfCfg perf[MAX_PERF_SCHEDULES]; // item 12a
    int numPerf = 0;
    int recheckMin = RECHECK_DEFAULT_MIN; // hc_rchk: offline / backup recheck interval (minutes)
};

int getRecheckMin();
void setRecheckMin(int m);

bool isEnabled();
void setEnabled(bool en);

// rc.2 (item 14): donation defaults of a fresh install (50 % 256 Foundation / 50 % Justice for Fury).
// factoryDefaults() is only called by Config::init() when the settings store is completely blank
// (plan CB_FRESH: nothing in NVS, no raw store bound to it), so an OTA never touches saved pools.
void factoryDefaults(JsonDocument &doc);
// true while the factory donation pools are still in use (marker hc_dflt + both default users unchanged)
bool defaultsActive();

void loadState(HcState &st);
void scheduleToJson(const ScheduleCfg &s, JsonObject obj);
bool parseSchedule(JsonVariantConst v, ScheduleCfg &s);

// store (validated) base profile / schedules
void saveBase(const PoolProfile &p);
void saveSchedules(const ScheduleCfg *s, int n);
void perfToJson(const PerfCfg &s, JsonObject obj);
bool parsePerf(JsonVariantConst v, PerfCfg &s);
void savePerf(const PerfCfg *s, int n);

} // namespace hc
