// hcukOS v2.0.0-alpha.2 - pure logic (no ESP-IDF, host unit-tested in test/hcukos/test_hc_alpha2.cpp):
// - multi-coin price screen: one row per distinct coin that is being mined, share of the hashrate, block height,
//   paging (max 3 rows per page, 2 pages for 4..6 coins)
// - price sources: Coinbase spot (per pair), CoinGecko simple price (no key) as the fallback, GBP -> USD
// - session best vs all-time best (the LCD "SESSION BEST" must start at 0 after a reboot)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <ArduinoJson.h>
#include "hc_coin.h"

namespace hc {

// ---------------------------------------------------------------- coin rows
struct CoinChanIn {
    int coin;          // CoinId (COIN_UNKNOWN / COIN_AUTO = not detected: skipped)
    int effPermille;   // share of the total hashrate that goes to this connection (0 = offline / unused)
    uint32_t height;   // block height of the connection's job (0 = unknown)
};
struct CoinRowOut {
    uint8_t coin;
    int sharePermille; // summed over every connection on this coin
    uint32_t height;   // height of the connection with the largest share on that coin
    int nConn;
};
static const int COIN_ROWS_MAX = 6;

// groups the live connections by coin; rows sorted by share (largest first, ties by coin id)
inline int buildCoinRows(const CoinChanIn *in, int n, CoinRowOut *out, int maxOut)
{
    int rows = 0;
    int bestEff[COIN_ROWS_MAX] = {0};
    for (int i = 0; i < n && i < 16; i++) {
        if (in[i].effPermille <= 0 || in[i].coin <= COIN_AUTO || in[i].coin >= COIN_COUNT) continue;
        int r = -1;
        for (int k = 0; k < rows; k++) if (out[k].coin == in[i].coin) { r = k; break; }
        if (r < 0) {
            if (rows >= maxOut || rows >= COIN_ROWS_MAX) continue;
            r = rows++;
            out[r].coin = (uint8_t) in[i].coin;
            out[r].sharePermille = 0;
            out[r].height = 0;
            out[r].nConn = 0;
            bestEff[r] = -1;
        }
        out[r].sharePermille += in[i].effPermille;
        out[r].nConn++;
        if (in[i].effPermille > bestEff[r] || (in[i].effPermille == bestEff[r] && in[i].height > out[r].height)) {
            bestEff[r] = in[i].effPermille;
            if (in[i].height) out[r].height = in[i].height;
        }
    }
    for (int a = 1; a < rows; a++) { // insertion sort (<= 6 rows)
        CoinRowOut t = out[a];
        int b = a - 1;
        while (b >= 0 && (out[b].sharePermille < t.sharePermille ||
                          (out[b].sharePermille == t.sharePermille && out[b].coin > t.coin))) { out[b + 1] = out[b]; b--; }
        out[b + 1] = t;
    }
    return rows;
}

// 1..3 coins: one page; 4..6: two pages (3 + the rest)
inline int coinPageCount(int rows) { return rows <= 3 ? 1 : 2; }
inline void coinPageRange(int rows, int page, int *first, int *count)
{
    int pages = coinPageCount(rows);
    if (page < 0) page = 0;
    if (page >= pages) page = pages - 1;
    *first = page * 3;
    int left = rows - *first;
    *count = left < 0 ? 0 : (left > 3 ? 3 : left);
}

// ---------------------------------------------------------------- price sources
// CoinGecko ids (api.coingecko.com/api/v3/simple/price?ids=...&vs_currencies=gbp,usd,eur): no key
inline const char *geckoId(int coin)
{
    switch (coin) {
    case COIN_BTC: return "bitcoin";
    case COIN_BCH: return "bitcoin-cash";
    case COIN_XEC: return "ecash";
    case COIN_DGB: return "digibyte";
    case COIN_LCC: return "litecoin-cash";
    case COIN_PPC: return "peercoin";
    case COIN_NMC: return "namecoin";
    case COIN_AUR: return "auroracoin";
    case COIN_BC2: return "bitcoinii"; // rc.1 item 29: CoinGecko id, verified 2026-12-16 (symbol BC2, bitcoin-ii.org); Coinbase does not list BC2
    case COIN_FB: return "fractal-bitcoin"; // v2.1: Fractal Bitcoin
    case COIN_BCH2: return "bitcoin-cash-2"; // v2.1: BCH2
    case COIN_5TRAT: return ""; // v2.1: 5TRAT is not exchange-traded; price stays blank
    default: return "";
    }
}
inline int coinFromGeckoId(const char *id)
{
    for (int c = COIN_BTC; c < COIN_COUNT; c++) if (!strcmp(id, geckoId(c))) return c;
    return -1;
}
enum PriceSrc : uint8_t { PSRC_NONE = 0, PSRC_COINBASE = 1, PSRC_GECKO = 2 };
inline const char *priceSrcName(int s) { return s == PSRC_COINBASE ? "Coinbase" : s == PSRC_GECKO ? "CoinGecko" : ""; }

// parse a CoinGecko simple-price body for one coin. `want` = "gbp" / "usd" / "eur" (lower case).
// result: price in `want` when listed, else the USD price (usedUsd = true), else 0 (not listed / no price)
inline double parseGeckoPrice(const char *json, int coin, const char *want, bool *usedUsd)
{
    if (usedUsd) *usedUsd = false;
    const char *id = geckoId(coin);
    if (!json || !id[0]) return 0;
    JsonDocument doc;
    if (deserializeJson(doc, json) != DeserializationError::Ok) return 0;
    JsonObjectConst o = doc[id].as<JsonObjectConst>();
    if (o.isNull()) return 0;
    double p = o[want].is<double>() || o[want].is<int>() ? o[want].as<double>() : 0;
    if (p > 0) return p;
    double u = o["usd"].is<double>() || o["usd"].is<int>() ? o["usd"].as<double>() : 0;
    if (u > 0) { if (usedUsd) *usedUsd = true; return u; }
    return 0;
}

// per-coin price state machine (the firmware keeps one per coin)
enum PriceState : uint8_t { PS_LOADING = 0, PS_OK = 1, PS_NONE = 2, PS_ERROR = 3 };
inline const char *priceStateText(int st, const char *ticker, const char *src, char *buf, size_t len)
{
    switch (st) {
    case PS_OK: snprintf(buf, len, "%s spot", src); break;
    case PS_NONE: snprintf(buf, len, "no %s price on Coinbase or CoinGecko", ticker); break;
    case PS_ERROR: snprintf(buf, len, "price source unreachable, retrying"); break;
    default: snprintf(buf, len, "fetching the price ..."); break;
    }
    return buf;
}

// ---------------------------------------------------------------- live tags / alert coin
// tag stored with a best-share / block record: the coin is read from the LIVE detection when the share is found
// (alpha.1 used a copy refreshed every ~10 s)
inline uint32_t liveShareTag(int coinId, uint8_t hostIdx)
{
    return coinId > COIN_AUTO && coinId < COIN_COUNT ? ((uint32_t) (uint8_t) (coinId + 1) | ((uint32_t) hostIdx << 8)) : ((uint32_t) hostIdx << 8);
}
// the simulated block is raised on the connection that carries the most hashrate (= the coin the user is mining now)
inline int simBlockChannel(const int *mainChPerRow, int rows) { return rows > 0 ? mainChPerRow[0] : 0; }

// ---------------------------------------------------------------- session best vs all-time best
// Model of the two numbers the LCD stats screen shows. The all-time best comes from flash / NVS and is seeded at boot;
// the session best starts at 0 on every boot (alpha.1 showed the all-time string as "SESSION BEST").
struct BestPair {
    uint64_t session = 0;
    uint64_t allTime = 0;
    void resetSession() { session = 0; } // alpha.3: "Reset best shares" (Top Shares reset) also restarts the session best
    void seedAllTime(uint64_t v) { if (v > allTime) allTime = v; } // history load / migration: never touches the session
    void onShare(double diff)
    {
        uint64_t d = diff > 0 ? (uint64_t) diff : 0;
        if (d > session) session = d;
        if (d > allTime) allTime = d;
    }
};

} // namespace hc
