// hcukOS beta6 - per-pool coin ticker: manual override, else auto-detected from the pool's
// host / name / user string (address prefix) and from the decoded coinbase (witness commitment,
// block subsidy vs height, height range). Ambiguous = "?" (BTC vs BCH vs XEC vs NMC with legacy
// addresses only). Pure C++ (no ESP-IDF), host unit-tested in test/hcukos/test_hc_beta6.cpp.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include "hc_coinbase.h"

namespace hc {

// ids are stored in NVS (hc_s<n>_coin): never renumber
enum CoinId : uint8_t {
    COIN_AUTO = 0, // setting only: detect
    COIN_BTC = 1, COIN_BCH = 2, COIN_XEC = 3, COIN_DGB = 4, COIN_LCC = 5, COIN_PPC = 6, COIN_NMC = 7, COIN_AUR = 8,
    COIN_BC2 = 9, // rc.1 item 29: Bitcoin II (SHA-256); appended, ids are stored in NVS
    COIN_FB = 10, // v2.1: Fractal Bitcoin (SHA-256)
    COIN_BCH2 = 11, // v2.1: Bitcoin Cash II / BCH2 (SHA-256)
    COIN_5TRAT = 12, // v2.1: 5TRAT (SHA-256, no exchange price)
    COIN_COUNT = 13,
    COIN_UNKNOWN = 255 // result only: ambiguous ("?")
};
enum CoinSrc : uint8_t { CSRC_NONE = 0, CSRC_MANUAL, CSRC_NAME, CSRC_ADDR, CSRC_CHAIN, CSRC_WITNESS };

inline const char *coinTicker(int id)
{
    switch (id) {
    case COIN_BTC: return "BTC";
    case COIN_BCH: return "BCH";
    case COIN_XEC: return "XEC";
    case COIN_DGB: return "DGB";
    case COIN_LCC: return "LCC";
    case COIN_PPC: return "PPC";
    case COIN_NMC: return "NMC";
    case COIN_AUR: return "AUR";
    case COIN_BC2: return "BC2";
    case COIN_FB: return "FB";
    case COIN_BCH2: return "BCH2";
    case COIN_5TRAT: return "5TRAT";
    case COIN_AUTO: return "Auto";
    default: return "?";
    }
}
// ticker (any case) or "auto" -> id; -1 = not a known value
inline int coinFromTicker(const char *s)
{
    if (!s) return -1;
    if (!strcasecmp(s, "auto") || !s[0]) return COIN_AUTO;
    for (int i = COIN_BTC; i < COIN_COUNT; i++)
        if (!strcasecmp(s, coinTicker(i))) return i;
    return -1;
}
// smallest unit per coin (the coinbase values are in these units)
inline uint64_t coinUnitsPerCoin(int id)
{
    if (id == COIN_XEC) return 100;     // eCash: 1 XEC = 100 satoshis
    if (id == COIN_PPC) return 1000000; // Peercoin: 6 decimals
    return 100000000ULL;
}
inline const char *coinSrcName(int s)
{
    switch (s) {
    case CSRC_MANUAL: return "manual";
    case CSRC_NAME: return "pool name/host";
    case CSRC_ADDR: return "address format";
    case CSRC_CHAIN: return "chain data";
    case CSRC_WITNESS: return "witness commitment + subsidy";
    default: return "ambiguous";
    }
}

struct CoinSignals {
    const char *host = "";
    const char *name = "";
    const char *user = "";
    int override_ = COIN_AUTO;
    // decoded coinbase of the pool's current job (tplValid = false: none yet)
    bool tplValid = false;
    uint32_t height = 0;
    uint64_t totalSat = 0;
    int payoutSpkType = SPK_UNKNOWN;
    bool witnessCommit = false; // an OP_RETURN output starting aa21a9ed
    uint32_t nowUnix = 0;       // 0 = clock not synced
    const char *tag = "";       // v2 final: printable coinbase text after the height (e.g. "/ViaBTC/")
};
struct CoinResult { uint8_t id = COIN_UNKNOWN; uint8_t src = CSRC_NONE; };

// does `hay` (lower-cased by us) contain `word` as a whole alphanumeric token (short tickers) ...
inline bool coinHasToken(const char *hay, const char *word)
{
    if (!hay || !hay[0]) return false;
    size_t wl = strlen(word);
    const char *p = hay;
    while (*p) {
        while (*p && !isalnum((unsigned char) *p)) p++;
        const char *s = p;
        while (*p && isalnum((unsigned char) *p)) p++;
        if ((size_t) (p - s) == wl && !strncasecmp(s, word, wl)) return true;
    }
    return false;
}
// ... or as a substring (long names only)
inline bool coinHasSub(const char *hay, const char *word)
{
    if (!hay) return false;
    size_t wl = strlen(word);
    for (const char *p = hay; *p; p++)
        if (!strncasecmp(p, word, wl)) return true;
    return false;
}

// hint from a pool label (host or name)
inline int coinFromLabel(const char *s)
{
    if (!s || !s[0]) return COIN_AUTO;
    // v2.1: 5TRAT, BCH2, FB checked before BCH / BTC so substrings never misclassify
    // v2.1.0-rc3: whole token "5trat" only ("5TRAT", "/5TRAT/", "5trat-solo", "pool.5trat.com"). The substring test
    // also matched the "5tratumOS" software signature in StratumOS coinbase tags ("mined by ... on 5tratumOS/").
    if (coinHasToken(s, "5trat")) return COIN_5TRAT;
    if (coinHasSub(s, "bch2") || coinHasSub(s, "bch-2") || coinHasSub(s, "bitcoincash2") || coinHasSub(s, "bitcoincashii") || coinHasSub(s, "bitcoin-cash-2") || coinHasSub(s, "bitcoin-cash-ii")) return COIN_BCH2;
    if (coinHasSub(s, "fractal") || coinHasSub(s, "fracattack") || coinHasToken(s, "fb")) return COIN_FB;
    if (coinHasSub(s, "bitcoincash") || coinHasSub(s, "bitcoin-cash") || coinHasSub(s, "bitcoin cash") || coinHasToken(s, "bch") || coinHasToken(s, "bchn")) return COIN_BCH;
    if (coinHasSub(s, "litecoincash") || coinHasSub(s, "litecoin-cash") || coinHasToken(s, "lcc")) return COIN_LCC;
    if (coinHasSub(s, "ecash") || coinHasToken(s, "xec")) return COIN_XEC;
    if (coinHasSub(s, "digibyte") || coinHasToken(s, "dgb")) return COIN_DGB;
    if (coinHasSub(s, "peercoin") || coinHasToken(s, "ppc")) return COIN_PPC;
    if (coinHasSub(s, "namecoin") || coinHasToken(s, "nmc")) return COIN_NMC;
    if (coinHasSub(s, "auroracoin") || coinHasToken(s, "aur")) return COIN_AUR;
    // rc.1 item 29: Bitcoin II before the "bitcoin" substring test ("bitcoin-ii" contains "bitcoin").
    // Only explicit labels count: BC2 shares BTC address formats, so addresses never decide BC2.
    if (coinHasSub(s, "bitcoinii") || coinHasSub(s, "bitcoin-ii") || coinHasSub(s, "bitcoin_ii") ||
        coinHasSub(s, "bitcoin ii") || coinHasSub(s, "bitcoin2") || coinHasSub(s, "bc2")) return COIN_BC2; // "bc2" anywhere in the text, e.g. "/AxeBC2/" (Bellatrix pool 1)
    if (coinHasSub(s, "bitcoin") || coinHasToken(s, "btc")) return COIN_BTC;
    return COIN_AUTO;
}

inline bool isB58Char(char c) { return isalnum((unsigned char) c) && c != '0' && c != 'O' && c != 'I' && c != 'l'; }

// v2 final: cashaddr (BCH) without the prefix. Charset qpzry9x8gf2tvdw0s3jn54khce6mua7l, checksum polymod with the
// "bitcoincash" prefix expansion must be 1. Checked on the part before the ".worker" suffix.
inline uint64_t cashPolyStep(uint64_t c, uint8_t d)
{
    uint8_t c0 = (uint8_t) (c >> 35);
    c = ((c & 0x07ffffffffULL) << 5) ^ d;
    if (c0 & 0x01) c ^= 0x98f2bc8e61ULL;
    if (c0 & 0x02) c ^= 0x79b76d99e2ULL;
    if (c0 & 0x04) c ^= 0xf33e5fb3c4ULL;
    if (c0 & 0x08) c ^= 0xae2eabe2a8ULL;
    if (c0 & 0x10) c ^= 0x1e4f43e470ULL;
    return c;
}
inline bool bareCashAddrIsBch(const char *u)
{
    if (!u) return false;
    static const char cs[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
    uint8_t v[64];
    size_t n = 0;
    while (u[n] && u[n] != '.' && u[n] != '_') {
        const char *q = strchr(cs, tolower((unsigned char) u[n]));
        if (!q || n >= 60) return false;
        v[n++] = (uint8_t) (q - cs);
    }
    if (n != 42 && n != 56) return false; // 160-bit (42) or 256-bit (56, token-aware P2SH32 / future) payloads + checksum
    uint64_t c = 1;
    const char *pre = "bitcoincash";
    for (const char *p = pre; *p; p++) c = cashPolyStep(c, (uint8_t) (*p & 0x1f));
    c = cashPolyStep(c, 0);
    for (size_t i = 0; i < n; i++) c = cashPolyStep(c, v[i]);
    return c == 1;
}

// hint from the stratum user ("<address>.<worker>"): cashaddr / bech32 prefix or a base58 first character
inline int coinFromUser(const char *u)
{
    if (!u || !u[0]) return COIN_AUTO;
    if (!strncasecmp(u, "bitcoincash:", 12)) return COIN_BCH;
    if (!strncasecmp(u, "ecash:", 6)) return COIN_XEC;
    if (!strncasecmp(u, "bc1", 3)) return COIN_BTC;
    if (!strncasecmp(u, "dgb1", 4)) return COIN_DGB;
    if (!strncasecmp(u, "lcc1", 4)) return COIN_LCC;
    if (!strncasecmp(u, "pc1", 3)) return COIN_PPC;
    if (!strncasecmp(u, "nc1", 3)) return COIN_NMC;
    // v2 final: a BCH cashaddr is often sent WITHOUT the "bitcoincash:" prefix ("q..." / "p...", 42 chars).
    // Only an exact cashaddr (charset + checksum, mainnet prefix) counts, so nothing else is taken for BCH.
    if (bareCashAddrIsBch(u)) return COIN_BCH;
    // base58check address (26..35 chars before the worker suffix)
    size_t n = 0;
    while (u[n] && u[n] != '.' && u[n] != '_' && isB58Char(u[n])) n++;
    if (n >= 26 && n <= 35 && (u[n] == 0 || u[n] == '.' || u[n] == '_')) {
        switch (u[0]) {
        case 'D': return COIN_DGB; // version 0x1e
        case 'C': return COIN_LCC; // 0x1c
        case 'P': return COIN_PPC; // 0x37
        case 'M': case 'N': return COIN_NMC; // 0x34
        case 'A': return COIN_AUR; // 0x17
        default: break;
        }
    }
    return COIN_AUTO;
}

// BTC subsidy at a height, in satoshi (0 after 64 halvings)
inline uint64_t btcSubsidy(uint32_t h)
{
    uint32_t halv = h / 210000;
    return halv >= 64 ? 0 : (5000000000ULL >> halv);
}
// is `height` in the range Bitcoin has at this time (block 840000 = 2024-04-20 17:09 UTC, ~10 min blocks)?
inline bool btcHeightPlausible(uint32_t height, uint32_t nowUnix)
{
    if (!nowUnix) return true; // no clock: cannot check
    double exp = 840000.0 + ((double) nowUnix - 1713571767.0) / 600.0;
    double d = (double) height - exp;
    if (d < 0) d = -d;
    return d <= exp * 0.04;
}

// v2.0.0-alpha.2: Auroracoin (AUR) is ~5.98 M blocks high (Dec 2026, 1 block/min = ~1430/day). Before alpha.2 every
// chain above 3 M blocks was taken for DigiByte, so an AUR pool with no label / address hint showed "DGB".
inline bool aurHeightPlausible(uint32_t height, uint32_t nowUnix)
{
    if (!nowUnix) return height >= 4500000 && height <= 9000000;
    double exp = 5977500.0 + ((double) nowUnix - 1796774400.0) / 60.5;
    double d = (double) height - exp;
    if (d < 0) d = -d;
    return d <= exp * 0.04;
}

// rc.1: DigiByte counts every block of its 5 algorithms, ~1 block / 15 s: 24 743 410 on 2026-12-16.
// Plausible = within 12 % of the expected height (covers the 22.8 M / 25.4 M test jobs); without a clock a wide
// fixed band (20 M .. 30 M) is used. Heights outside are not taken for DGB.
inline bool dgbHeightPlausible(uint32_t height, uint32_t nowUnix)
{
    if (!nowUnix) return height >= 20000000 && height <= 30000000;
    double exp = 24743410.0 + ((double) nowUnix - 1797379359.0) / 15.0;
    double d = (double) height - exp;
    if (d < 0) d = -d;
    return d <= exp * 0.12;
}

inline CoinResult detectCoin(const CoinSignals &s)
{
    CoinResult r;
    if (s.override_ > COIN_AUTO && s.override_ < COIN_COUNT) { r.id = (uint8_t) s.override_; r.src = CSRC_MANUAL; return r; }
    int c = coinFromLabel(s.name);
    if (c == COIN_AUTO) c = coinFromLabel(s.host);
    int a = coinFromUser(s.user);
    // v2.0.0-alpha.2: a payout-address format is the truth about the chain: when a pool name / host label says
    // something else (e.g. the name was left at "DGB solo" after the pool was changed to AUR), the address wins
    if (c != COIN_AUTO && (a == COIN_AUTO || a == c)) { r.id = (uint8_t) c; r.src = CSRC_NAME; return r; }
    if (a != COIN_AUTO) { r.id = (uint8_t) a; r.src = CSRC_ADDR; return r; }
    if (!s.tplValid) return r;
    // v2 final (BCH auto-detect): a legacy-address BCH pool looks exactly like BTC, but many BCH pools write the
    // coin into the coinbase text ("/BCH/...", "Bitcoin Cash"). Only consulted when name, host and address said nothing.
    {
        int t = coinFromLabel(s.tag);
        if (t != COIN_AUTO) { r.id = (uint8_t) t; r.src = CSRC_CHAIN; return r; }
    }
    // rc.1 (DGB ticker glitch): "tall chain = DGB" only when the height is plausible for DigiByte at the current
    // time. Before, any height >= 15 M counted as DGB, so a job whose height was not decoded yet / decoded oddly
    // (or a template that was not this chain) showed "DGB" until detection settled. Anything outside the window
    // stays "?" (neutral placeholder on the LCD price screen and the web).
    if (dgbHeightPlausible(s.height, s.nowUnix)) { r.id = COIN_DGB; r.src = CSRC_CHAIN; return r; }
    if (aurHeightPlausible(s.height, s.nowUnix) && s.totalSat >= 50000000ULL && s.totalSat <= 100000000000ULL) {
        r.id = COIN_AUR; r.src = CSRC_CHAIN; return r;
    }
    bool segwit = s.payoutSpkType == SPK_P2WPKH || s.payoutSpkType == SPK_P2WSH || s.payoutSpkType == SPK_P2TR;
    uint64_t sub = btcSubsidy(s.height);
    bool subFits = sub > 0 && s.totalSat >= sub && s.totalSat <= sub + 1000000000ULL; // + up to 10 BTC of fees
    if ((segwit || s.witnessCommit) && subFits && btcHeightPlausible(s.height, s.nowUnix)) {
        r.id = COIN_BTC; r.src = CSRC_WITNESS;
    }
    return r; // legacy-only coinbase: BTC / BCH / XEC / NMC look the same -> "?"
}

// v2.0.0-alpha.2: the ticker follows the LIVE connection (host / user it is connected with now, backup included).
// Returns true when the connection changed since the last call (pool switch, backup failover, edited pool): the caller
// then drops the old job template so a stale height / payout cannot decide the coin of the new pool.
inline bool coinConnChanged(char *lastHost, size_t hn, char *lastUser, size_t un, const char *host, const char *user)
{
    host = host ? host : "";
    user = user ? user : "";
    if (!strncmp(lastHost, host, hn - 1) && !strncmp(lastUser, user, un - 1)) return false;
    strncpy(lastHost, host, hn - 1); lastHost[hn - 1] = 0;
    strncpy(lastUser, user, un - 1); lastUser[un - 1] = 0;
    return true;
}

} // namespace hc
