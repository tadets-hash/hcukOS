// hcukOS v2.1.0-rc9 - Block-Found Auto Pool Switch: pure decision logic (host unit-tested in
// test/hcukos/test_hc_rc9.cpp). Per split slot, OFF by default. When a block found by that slot is
// verified on-chain with the chosen number of confirmations, the slot's main and backup swap roles
// (ping-pong on later blocks). Orphaned, unverifiable or backup-down: stay put.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "ArduinoJson.h"
#include <ctype.h>

namespace hc {
namespace bf {

enum Verdict : uint8_t {
    V_WAIT = 0,      // not on chain yet / not enough confirmations / check failed: keep waiting
    V_CONFIRMED = 1, // in the best chain with >= required confirmations: swap
    V_ORPHANED = 2,  // another block is in the best chain at that height, or the explorer marks it stale
    V_GAVE_UP = 3,   // never verifiable within the time limit: stay put
};

struct ExplorerBlock {
    bool reached = false;    // HTTP 200 with a parseable answer
    bool found = false;      // the explorer knows this hash
    bool inBest = false;     // in the best chain
    bool stale = false;      // explorer marks it stale / orphaned
    long height = 0;         // height of this block (0 = unknown)
    long tip = 0;            // best chain tip height (0 = unknown)
    bool heightTaken = false; // canonical hash at the candidate height differs from ours
};

inline int clampConfs(int c) { return c < 1 ? 1 : (c > 100 ? 100 : c); }

inline long confirmations(const ExplorerBlock &b)
{
    if (!b.found || !b.inBest || b.height <= 0 || b.tip <= 0) return 0;
    return b.tip >= b.height ? b.tip - b.height + 1 : 0;
}

// Decide from one explorer answer. ageS: seconds since the candidate was found.
// graceS: how long a missing block is treated as "not propagated yet" before it counts as orphaned
// when another block holds its height.
inline Verdict decide(const ExplorerBlock &b, int needConfs, long ageS, long graceS, long giveUpS)
{
    needConfs = clampConfs(needConfs);
    if (b.reached && b.found) {
        if (b.stale || !b.inBest) return ageS >= graceS ? V_ORPHANED : V_WAIT;
        long c = confirmations(b);
        if (c >= needConfs) return V_CONFIRMED;
        return ageS >= giveUpS ? V_GAVE_UP : V_WAIT;
    }
    if (b.reached && !b.found && b.heightTaken && ageS >= graceS) return V_ORPHANED;
    return ageS >= giveUpS ? V_GAVE_UP : V_WAIT;
}

// explorer base URL per coin ticker (mempool / esplora style). "" = no explorer known.
inline const char *explorerFor(const char *coin)
{
    if (!coin) return "";
    if (!strcasecmp(coin, "BTC")) return "https://mempool.space";
    if (!strcasecmp(coin, "BCH")) return "https://bchexplorer.cash";
    if (!strcasecmp(coin, "DGB")) return "https://digiexplorer.info";
    if (!strcasecmp(coin, "FB")) return "https://mempool.fractalbitcoin.io";
    return "";
}

// True for RFC 1918 private IPv4 addresses (10/8, 172.16/12, 192.168/16).
inline bool isPrivateLanIpv4(const char *host)
{
    if (!host) return false;
    int o[4] = {0, 0, 0, 0};
    const char *p = host;
    for (int i = 0; i < 4; i++) {
        int digits = 0;
        while (*p >= '0' && *p <= '9') {
            o[i] = o[i] * 10 + (*p - '0');
            if (++digits > 3 || o[i] > 255) return false;
            p++;
        }
        if (!digits) return false;
        if (i < 3) {
            if (*p != '.') return false;
            p++;
        }
    }
    if (*p) return false;
    return o[0] == 10 || (o[0] == 172 && o[1] >= 16 && o[1] <= 31) || (o[0] == 192 && o[1] == 168);
}

// hcukPOOL web port for a private LAN pool endpoint (stratum 433x -> web 4330, 434x -> 4340, 435x -> 4350)
inline int hcukPoolWebPort(const char *host, int stratumPort)
{
    if (!isPrivateLanIpv4(host)) return 0;
    if (stratumPort >= 4330 && stratumPort <= 4339) return 4330;
    if (stratumPort >= 4340 && stratumPort <= 4349) return 4340;
    if (stratumPort >= 4350 && stratumPort <= 4359) return 4350;
    return 0;
}

// Read-only, no-login LAN summary of hcukPOOL: BTC 4338, BCH 4348, DGB 4358.
inline int hcukPoolSummaryPort(const char *host, int stratumPort)
{
    int web = hcukPoolWebPort(host, stratumPort);
    return web ? web + 8 : 0;
}

// The summary only carries the height of the pool's latest non-test block, not its hash.
// This is an informational pool signal only; the explorer check of the exact hash decides the switch.
inline bool summaryReportsBlock(JsonVariantConst doc, int summaryPort, const char *coin, uint32_t height)
{
    if (!height || !summaryPort) return false;
    const char *expected = summaryPort == 4338 ? "BTC" : summaryPort == 4348 ? "BCH" : summaryPort == 4358 ? "DGB" : "";
    const char *schema = doc["schema"] | "";
    const char *ticker = doc["ticker"] | "";
    if (strcmp(schema, "hcuk-cyd-summary-v1") || !*expected || strcasecmp(ticker, expected)) return false;
    if (coin && *coin && strcmp(coin, "?") && strcasecmp(coin, "Auto") && strcasecmp(coin, ticker)) return false;
    JsonVariantConst pool = doc["pool"];
    if ((pool["blocks_found"] | 0) <= 0) return false;
    JsonVariantConst last = pool["last_block"];
    if (!last.is<JsonObjectConst>() || (last["is_test"] | true)) return false;
    return (last["height"] | 0u) == height;
}

inline bool validHash(const char *h)
{
    if (!h || strlen(h) != 64) return false;
    for (int i = 0; i < 64; i++) if (!isxdigit((unsigned char) h[i])) return false;
    return true;
}

} // namespace bf
} // namespace hc

namespace hc {
namespace bf {
// firmware side (hc_bfswitch.cpp)
void start();
bool enabled(int slot);
int confirmationsNeeded(int slot);
bool swapped(int slot);
void logEvent(int slot, const char *text);
// called from the ASIC result path when a nonce meets the network difficulty
void onWinningBlock(int ch, int slot, const char *coin, const char *host, int port, uint32_t height, const uint8_t hashBe[32]);
void toJson(JsonObject o);
bool fromJson(JsonObjectConst o);
} // namespace bf
} // namespace hc
