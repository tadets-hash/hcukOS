// hcukOS beta5 - alerts (possible block / new best, LCD + web + webhook), block templates decoded
// from the stratum coinbase, per-connection uptime, quiet hours, chart history (PSRAM rings +
// hourly ring in NVS), dashboard UI preferences and the settings backup.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include "ArduinoJson.h"
#include "hc_core.h"

namespace hc {

// ------------------------------------------------------------- start-up
void beta5Init();           // early (before the stratum manager): config, history buffers (PSRAM)
// HashChaser service task, every 5 s (history sampling, NVS, quiet hours, alert delivery).
// effPermilleBySlot: effective share per configured pool (nullptr = stock single pool)
void beta5Service(int tick, const int *effPermilleBySlot);
void setChannelSlots(const volatile int *slots); // configured pool (slot) of every connection

// ------------------------------------------------------------- templates (stratum manager task)
void templateUpdate(int ch, const char *coinb1, const char *coinb2, int en1Len, int en2Len, const char *jobId = nullptr);
void templateClear(int ch);
void templatesToJson(JsonObject obj);
// beta6: coin of a connection ("BTC", ..., "?" = ambiguous) and the smallest units per coin
const char *coinTickerForChannel(int ch);
uint64_t coinUnitsForChannel(int ch);
uint8_t coinIdForChannel(int ch);   // v2: CoinId (COIN_UNKNOWN = "?")
// v2: height and the miner's payout of the current job of a connection (false = no template)
bool templateBlockInfo(int ch, uint32_t *height, uint64_t *payoutSat);
// v2.1: height-offset fix — look up cached height/payout by winning share's job_id first
bool templateBlockInfoForJob(int ch, const char *jobId, uint32_t *height, uint64_t *payoutSat);

// ------------------------------------------------------------- connections
void connEvent(int ch, bool connected);
uint32_t connUptimeS(int ch); // 0 = not connected
void rejectEvent(int ch);
uint32_t sessionUptimeS();    // miner uptime (s)

// ------------------------------------------------------------- alerts
// called from the best-share path with the values before this share was recorded
void alertCheckNamed(int ch, int slot, const char *worker, double diff, double netDiff, double prevAll,
                     double prev24, uint32_t ts, uint32_t uptimeS);
const char *alertHookGateText(int alertType); // why the webhook will (not) get this alert type
void alertTest();                              // test alert (LCD + web + webhook)
void alertsToJson(JsonObject obj, uint32_t sinceSeq);
bool alertsConfigFromJson(JsonObjectConst in); // Config keys, caller flushes
bool alertSuppressStockOverlay();              // the stock "found block" image is never shown

struct AlertLcd {
    uint32_t seq;
    uint8_t type;      // AlertType
    double diff;
    double other;      // network difficulty (possible block) / previous best (new best)
    char pool[24];     // pool display name
    char worker[24];
    char coin[8];
    char clock[8];     // "22:14" UK time
    uint32_t uptimeS;
};
// latest alert for the LCD (false = none newer than `afterSeq`)
bool alertLcdLatest(uint32_t afterSeq, AlertLcd &out);
bool alertLcdWake(uint8_t type);
bool quietWakeOnBest();
bool quietWakeOnBlock();                       // rc.4 (item 7)               // possible block wakes the LCD even in quiet hours
// rc.2 (item 9): POSSIBLE BLOCK! and NEW ALL-TIME BEST stay on the LCD until dismissed (button or web)
inline bool alertLatches(uint8_t type) { return type == ALERT_POSSIBLE_BLOCK || type == ALERT_BEST_ALL; }
// a new alert may replace the one on screen unless a latched one has a higher priority (block > all-time > rest)
inline bool alertMayReplace(uint8_t shown, uint8_t incoming)
{
    if (shown == ALERT_POSSIBLE_BLOCK) return incoming == ALERT_POSSIBLE_BLOCK;
    if (shown == ALERT_BEST_ALL) return incoming == ALERT_POSSIBLE_BLOCK || incoming == ALERT_BEST_ALL;
    return true;
}
void lcdAlertSetShown(uint8_t type, uint32_t seq); // LVGL task: what is on the LCD now (ALERT_NONE = nothing)
uint8_t lcdAlertShown(uint32_t *seq = nullptr);
void lcdAlertDismissRequest();                   // web "Dismiss": closes it on the next LVGL tick
bool lcdAlertDismissTake();                      // LVGL task

// ------------------------------------------------------------- quiet hours (LCD)
bool quietNow();            // updated by the service task every 5 s (false while OTA override is active)
void quietOtaOverride(bool active); // v2.1.0-rc4: auto-wake LCD & suppress Quiet Hours during GitHub/manual OTA
bool quietOtaActive();
void quietToJson(JsonObject obj);
bool quietFromJson(JsonObjectConst in);

// ------------------------------------------------------------- chart history
void histToJson(JsonObject obj, const char *range); // "1h" | "3h" | "24h" | "7d"
void histPrefsToJson(JsonObject obj);
bool lcdFollowTheme();
void webThemeCopy(char *buf, size_t len);               // chart legend chips + range (NVS config)
bool histPrefsFromJson(JsonObjectConst in);
void memToJson(JsonObject obj);                     // heap / PSRAM / NVS budget

// ------------------------------------------------------------- settings backup
void backupToJson(JsonDocument &doc);
int restoreFromJson(JsonObjectConst cfg); // returns the number of keys written (Config flushed)

} // namespace hc
