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
void v2ResetTop(); // alpha.3: Top 100 only
void v2ClearBlocks(); // v2.1: clear ONLY Blocks Found list + counters
void v2CaptureWinningBlock(int ch, const char *jobId, const uint8_t hashBe[32]); // v2.1: exact job height + block hash
bool v2SetBlockStatus(uint32_t ts, uint32_t height, uint8_t status); // v2.1: 0=pending,1=confirmed,2=orphaned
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

// pause hashing (schedules + Bitaxe-compatible /api/system/pause & /api/system/resume)
bool v2Paused();                  // ASICs are stopped by a pause schedule or API pause
bool v2ApiPaused();               // explicitly paused via POST /api/system/pause
const char *v2PauseInfo();        // "" or "API paused" or "<name> until HH:MM"
void v2PauseEvaluate(bool pauseActive, const char *name, int endMin); // service task, every 15 s
bool v2ApiPause();                // returns true if newly paused, false if already paused
bool v2ApiResume();               // returns true if restarting to resume, false if already running

// LCD price screen (v2.0.0-alpha.2): one row per distinct coin that is being mined
struct V2Coin {
    char ticker[8];
    char currency[4];   // the currency of `price` (the chosen one, or USD when the source has no price in it)
    char source[12];    // "Coinbase" / "CoinGecko"
    double price;       // 0 = unknown
    uint32_t ageS;      // since the last successful fetch
    uint8_t state;      // PriceState: 0 loading, 1 ok, 2 no price anywhere, 3 sources unreachable
    uint32_t height;    // block height of the pool's job, 0 = unknown
    int sharePermille;  // share of the hashrate on this coin
    int ch;             // main connection of the coin
};
static const int V2_COINS_MAX = 6;
// the LCD driver tells which connections are live and how the hashrate is split (once per LCD update)
void v2SetCoinChannels(const int *ch, const int *effPermille, int n);
// current rows (largest share first); returns the number of rows (0 = no coin detected yet)
int v2CoinRows(V2Coin *out, int max);

// per-pool coinbase verification (pools 3-6 and every backup; pools 1/2 use the stock keys)
uint16_t v2VerifyMode(int slot, bool backup);
uint16_t v2VerifyMaxFee(int slot, bool backup);
bool v2VerifyForce(int slot, bool backup);

// simulated block through the real alert path (no history / block log entry)
void v2SimulateBlock();

} // namespace hc
