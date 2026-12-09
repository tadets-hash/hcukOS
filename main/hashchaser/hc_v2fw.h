// hcukOS v2.0.0-alpha.1 - firmware side of hc_v2.h (long history in raw flash, blocks found,
// miner name, auto reboot, pause-hashing schedules, coin price for the LCD, pool QR, LCD rotation)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include "ArduinoJson.h"

namespace hc {

// raw flash area of the long history: two copies of 16 KB (A/B), above the hc_media area
static const uint32_t HIST2_FLASH_A = 0xFC4000;
static const uint32_t HIST2_FLASH_B = 0xFC8000;
static const uint32_t HIST2_FLASH_COPY = 0x4000;
static const uint32_t HIST2_FLASH_END = 0xFCC000;

struct BestStore;
void v2Init();                    // early (after beta5Init): config + long history (PSRAM, flash)
void v2Seed(const BestStore &b);  // first v2 boot: existing best shares -> long history
int v2AutoRebootHours();          // 0 = off
void v2Service(int tick);         // HashChaser service task, every 5 s
// hot path (after the NVS best-share record): daily best, top 100, possible blocks
void v2Share(int ch, int slot, double diff, double netDiff, uint32_t ts, uint16_t worker, uint32_t uptimeS);
uint32_t v2Tag(int ch);           // coin + pool host tag of a connection (ShareRec.rsv)
void v2Reset(bool includeAllTime);
void v2BestToJson(JsonObject obj, uint32_t now); // windows (24 h .. all time), top 100, blocks, hosts
const char *v2HostName(uint8_t idx, char *buf, size_t len);
// 30 days of hourly averages (hashrate GH/s, temperatures 0.1 degC)
void v2HrPush(uint32_t hourTs, uint16_t gh, int16_t asic, int16_t vr);
int v2HrSnapshot(uint32_t from, uint32_t *ts, uint16_t *gh, int16_t *asic, int16_t *vr, int max);
bool v2HrTemps(uint32_t hourTs, float &asic, float &vr);
// flush the long history now (service task), wait up to timeoutMs (any task)
bool v2FlushAndWait(int timeoutMs);
void v2RequestFlush();
bool v2FlushPending();
void v2DoFlush();                 // service task only

// settings
void v2SettingsToJson(JsonObject obj);
bool v2SettingsFromJson(JsonObjectConst in, bool *restartRequired);
const char *v2MinerName();        // sanitised, "" = not set
char *v2UserWithName(char *user); // takes ownership of a malloc'd user string, returns malloc'd user
bool v2LcdRotate();
int v2LcdRotateSec();
uint32_t v2PoolQrGen();           // changes when the pool QR link is saved
void v2PoolQrCopy(char *buf, size_t len); // "" = not set

// pause hashing (schedules)
bool v2Paused();                  // ASICs are stopped by a pause schedule
const char *v2PauseInfo();        // "" or "until 07:00"
void v2PauseEvaluate(bool pauseActive, const char *name, int endMin); // service task, every 15 s

// LCD: price + height of the coin of the main connection
struct V2Coin {
    char ticker[8];
    char currency[4];
    double price;     // 0 = unknown
    uint32_t ageS;    // since the last successful fetch
    bool supported;   // false = the price source has no such coin
    uint32_t height;  // 0 = unknown
    int ch;           // connection
};
void v2CoinInfo(V2Coin &out);
void v2SetMainChannel(int ch);

// per-pool coinbase verification (pools 3-6 and every backup; pools 1/2 use the stock keys)
uint16_t v2VerifyMode(int slot, bool backup);
uint16_t v2VerifyMaxFee(int slot, bool backup);
bool v2VerifyForce(int slot, bool backup);

// simulated block through the real alert path (no history / block log entry)
void v2SimulateBlock();

} // namespace hc
