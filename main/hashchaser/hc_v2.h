// hcukOS v2.0.0-alpha.1 - pure logic (no ESP-IDF, host unit-tested in test/hcukos/test_hc_v2.cpp):
// - network difficulty from nbits + the "possible block" candidate check (block-found alert fix)
// - coin / pool-host tags on best-share records
// - long history store (raw flash, A/B copies): 366 daily bests, top 100, blocks found, pool hosts,
//   30 days of hourly hashrate + ASIC / VR temperatures
// - schedule percentages with two decimals, miner name (worker + hostname), auto reboot
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>

#include "hc_core.h"

namespace hc {

// ---------------------------------------------------------------- block-found alert
// same formula as the stock calculateNetworkDifficulty() (utils.cpp)
inline double netDiffFromBits(uint32_t nBits)
{
    uint32_t mantissa = nBits & 0x007fffff;
    int exponent = (int) ((nBits >> 24) & 0xff);
    if (!mantissa) return 0;
    double target = (double) mantissa * pow(256.0, (double) (exponent - 3));
    if (!(target > 0)) return 0;
    return (pow(2.0, 208.0) * 65535.0) / target;
}

// v2 fix: the possible-block check used to receive the network difficulty only for shares above
// 1e9 ("diff > 1e9 ? netDiff : 0"). Small SHA-256 coins (AUR, PPC, NMC, LCC, ... on FenixPool) have a
// network difficulty far below 1e9, so a real block on them never raised the alert, while the
// Test button (which bypasses that path) worked. The caller now always passes the job's network
// difficulty; this returns the value handed to the alert path.
inline double alertNetDiff(double /*shareDiff*/, uint32_t nbits) { return netDiffFromBits(nbits); }

// is the share worth an alert check (cheap pre-filter on the hot path)
inline bool alertCandidate(double diff, double netDiff, double prevAll, double lowestTop)
{
    if (!(diff > 0)) return false;
    return diff > prevAll || (netDiff > 0 && diff >= netDiff) || diff > lowestTop;
}

inline bool isPossibleBlock(double diff, double netDiff) { return netDiff > 0 && diff >= netDiff; }

// ---------------------------------------------------------------- record tags (ShareRec.rsv)
// byte 0: coin id + 1 (0 = not recorded), byte 1: pool host index 1..HOSTS_N (0 = unknown)
inline uint32_t shareTag(uint8_t coinId, uint8_t host) { return (uint32_t) (uint8_t) (coinId + 1) | ((uint32_t) host << 8); }
inline bool shareHasCoin(const ShareRec &r) { return (r.rsv & 0xff) != 0; }
inline uint8_t shareCoin(const ShareRec &r) { return (uint8_t) ((r.rsv & 0xff) - 1); }
inline uint8_t shareHost(const ShareRec &r) { return (uint8_t) ((r.rsv >> 8) & 0xff); }

// ---------------------------------------------------------------- long history store
static const uint32_t HIST2_MAGIC = 0x32584348; // 'HCX2'
static const uint32_t HIST2_VERSION = 1;
static const int DAYS_N = 366;
static const int TOP_N = 100;
static const int BLOCKS_N = 32;
static const int HOSTS_N = 16;
static const int HOST_LEN = 40;
static const int HR30_N = 720; // 30 days of hours
static const int16_t HR_GAP = (int16_t) 0x8000;

struct DayRec {
    double diff;
    uint32_t ts;
    uint8_t slot;   // 0..5, 0xff unknown
    uint8_t coin;   // coin id + 1 (0 = unknown)
    uint8_t host;   // host index (0 = unknown)
    uint8_t rsv;
};
static_assert(sizeof(DayRec) == 16, "DayRec is persisted");

struct BlockRec {
    double diff;
    double netDiff;
    uint64_t rewardSat; // the miner's payout output of that job (smallest units), 0 = unknown
    uint32_t ts;
    uint32_t height;    // block height from the job's coinbase, 0 = unknown
    uint32_t uptime;
    uint16_t worker;
    uint8_t slot, coin, host, ch;
    uint16_t rsv;
    uint32_t rsv2;
};
static_assert(sizeof(BlockRec) == 48, "BlockRec is persisted");

struct HrRec {
    uint16_t total; // GH/s, 0xffff gap
    int16_t asic;   // 0.1 degC, HR_GAP gap
    int16_t vr;
};
static_assert(sizeof(HrRec) == 6, "HrRec is persisted");

inline int64_t ukDayKey(uint32_t ts)
{
    LocalTime lt = ukLocal(ts);
    return daysFromCivil(lt.year, (unsigned) lt.month, (unsigned) lt.day);
}

struct Hist2 {
    uint32_t magic;
    uint32_t version;
    DayRec days[DAYS_N];
    ShareRec top[TOP_N];       // sorted desc (tags in rsv)
    BlockRec blocks[BLOCKS_N]; // ring, newest at (blockHead - 1)
    uint32_t blockTotal;       // blocks ever recorded (may exceed BLOCKS_N)
    uint32_t blockHead;
    char hosts[HOSTS_N][HOST_LEN];
    uint32_t hrLastHour;
    uint16_t hrHead, hrCount;
    HrRec hr[HR30_N];
    // v2 final (item 19): worker + uptime of each daily best, parallel to days[] (same index).
    // Appended at the end so an alpha.1-4 copy (the bytes before these arrays) loads unchanged.
    uint8_t dayWorker[DAYS_N];    // WorkerTable index 1..BEST_WORKERS, 0 = unknown
    uint8_t dayUpMin[DAYS_N][3];  // uptime in whole minutes when the share was found, 24 bit LE, 0 = unknown

    void reset()
    {
        memset(this, 0, sizeof(*this));
        magic = HIST2_MAGIC;
        version = HIST2_VERSION;
    }
    bool valid() const
    {
        return magic == HIST2_MAGIC && version == HIST2_VERSION && blockHead < (uint32_t) BLOCKS_N &&
               hrHead < HR30_N && hrCount <= HR30_N;
    }

    // ---- daily bests (Europe/London calendar days, 366-entry ring)
    void daySetWho(size_t idx, uint16_t worker, uint32_t uptimeS)
    {
        dayWorker[idx] = (uint8_t) (worker <= 255 ? worker : 0);
        uint32_t m = uptimeS / 60;
        if (uptimeS && !m) m = 1; // found in the first minute: still "known"
        if (m > 0xffffffu) m = 0xffffffu;
        dayUpMin[idx][0] = (uint8_t) (m & 0xff);
        dayUpMin[idx][1] = (uint8_t) ((m >> 8) & 0xff);
        dayUpMin[idx][2] = (uint8_t) ((m >> 16) & 0xff);
    }
    uint32_t dayUptimeS(size_t idx) const
    {
        uint32_t m = (uint32_t) dayUpMin[idx][0] | ((uint32_t) dayUpMin[idx][1] << 8) | ((uint32_t) dayUpMin[idx][2] << 16);
        return m * 60;
    }
    bool dayRecord(double diff, uint32_t ts, uint8_t slot, uint8_t coin1, uint8_t host, uint16_t worker = 0,
                   uint32_t uptimeS = 0)
    {
        if (!(diff > 0) || ts < 1700000000u) return false;
        int64_t key = ukDayKey(ts);
        size_t idx = (size_t) (key % DAYS_N);
        DayRec &d = days[idx];
        if (d.ts == 0 || ukDayKey(d.ts) != key || diff > d.diff) {
            d.diff = diff; d.ts = ts; d.slot = slot; d.coin = coin1; d.host = host; d.rsv = 0;
            daySetWho(idx, worker, uptimeS);
            return true;
        }
        return false;
    }
    // index of the daily best of the last n calendar days (-1 = none)
    int bestDaysIdx(uint32_t now, int n) const
    {
        int bi = -1;
        if (now < 1700000000u || n <= 0) return -1;
        int64_t today = ukDayKey(now);
        for (int i = 0; i < DAYS_N; i++) {
            const DayRec &d = days[i];
            if (!d.ts || !(d.diff > 0) || d.ts > now + 300) continue;
            int64_t k = ukDayKey(d.ts);
            if (k > today || today - k >= n) continue;
            if (bi < 0 || d.diff > days[bi].diff) bi = i;
        }
        return bi;
    }
    // migration (item 19): a daily best recorded before this version has no worker / uptime; take them
    // from the same share if it is still in the top 100, the block log or one of the NVS best records.
    int dayRecoverWho(const ShareRec *recs, int n)
    {
        int got = 0;
        for (int i = 0; i < DAYS_N; i++) {
            const DayRec &d = days[i];
            if (!d.ts || !(d.diff > 0) || dayWorker[i] || dayUptimeS(i)) continue;
            for (int j = 0; j < n; j++) {
                const ShareRec &r = recs[j];
                if (r.ts != d.ts || r.diff != d.diff || (!r.worker && !r.uptime)) continue;
                daySetWho((size_t) i, r.worker, r.uptime);
                got++;
                break;
            }
        }
        return got;
    }
    // best of the last n calendar days including today (n = 1 -> today only)
    DayRec bestDays(uint32_t now, int n) const
    {
        DayRec best{};
        if (now < 1700000000u || n <= 0) return best;
        int64_t today = ukDayKey(now);
        for (int i = 0; i < DAYS_N; i++) {
            const DayRec &d = days[i];
            if (!d.ts || !(d.diff > 0) || d.ts > now + 300) continue;
            int64_t k = ukDayKey(d.ts);
            if (k > today || today - k >= n) continue;
            if (d.diff > best.diff) best = d;
        }
        return best;
    }

    // ---- top 100
    bool topRecord(const ShareRec &r)
    {
        if (!(r.diff > top[TOP_N - 1].diff)) return false;
        for (int i = 0; i < TOP_N; i++)
            if (top[i].diff == r.diff && top[i].ts == r.ts) return false; // same share twice
        int i = TOP_N - 1;
        while (i > 0 && top[i - 1].diff < r.diff) { top[i] = top[i - 1]; i--; }
        top[i] = r;
        return true;
    }
    int topCount() const
    {
        int n = 0;
        while (n < TOP_N && top[n].diff > 0) n++;
        return n;
    }

    // ---- blocks found
    void resetBlocks()
    {
        memset(blocks, 0, sizeof(blocks));
        blockTotal = 0;
        blockHead = 0;
    }
    void blockAdd(const BlockRec &b)
    {
        blocks[blockHead] = b;
        blockHead = (blockHead + 1) % BLOCKS_N;
        blockTotal++;
    }
    int blockCount() const { return blockTotal < (uint32_t) BLOCKS_N ? (int) blockTotal : BLOCKS_N; }
    // i = 0 newest
    const BlockRec &blockAt(int i) const { return blocks[(blockHead + BLOCKS_N * 2 - 1 - (uint32_t) i) % BLOCKS_N]; }
    BlockRec *blockAtMut(int i) { return &blocks[(blockHead + BLOCKS_N * 2 - 1 - (uint32_t) i) % BLOCKS_N]; }

    // ---- pool hosts (index 1..HOSTS_N)
    const char *host(uint8_t idx) const { return idx >= 1 && idx <= HOSTS_N ? hosts[idx - 1] : ""; }
    bool hostUsed(uint8_t idx) const
    {
        for (int i = 0; i < DAYS_N; i++) if (days[i].host == idx && days[i].ts) return true;
        for (int i = 0; i < TOP_N; i++) if (top[i].diff > 0 && shareHost(top[i]) == idx) return true;
        for (int i = 0; i < BLOCKS_N; i++) if (blocks[i].ts && blocks[i].host == idx) return true;
        return false;
    }
    // returns the index of `h` (lower-cased, max HOST_LEN-1 chars), adding it when needed; 0 = table full
    // `pinned` = indices currently in use outside this store (e.g. the NVS best-share rings)
    uint8_t hostIntern(const char *h, const uint8_t *pinned = nullptr, int nPinned = 0, bool *changed = nullptr)
    {
        if (!h || !h[0]) return 0;
        char n[HOST_LEN];
        size_t j = 0;
        for (size_t i = 0; h[i] && j + 1 < sizeof(n); i++) n[j++] = (char) tolower((unsigned char) h[i]);
        n[j] = 0;
        int empty = -1;
        for (int i = 0; i < HOSTS_N; i++) {
            if (!hosts[i][0]) { if (empty < 0) empty = i; continue; }
            if (!strcmp(hosts[i], n)) return (uint8_t) (i + 1);
        }
        if (empty < 0) {
            for (int i = 0; i < HOSTS_N && empty < 0; i++) {
                uint8_t idx = (uint8_t) (i + 1);
                bool pin = false;
                for (int p = 0; p < nPinned; p++) if (pinned[p] == idx) pin = true;
                if (!pin && !hostUsed(idx)) empty = i;
            }
        }
        if (empty < 0) return 0;
        memcpy(hosts[empty], n, j + 1);
        if (changed) *changed = true;
        return (uint8_t) (empty + 1);
    }

    // ---- 30 days of hourly averages
    bool hrPush(uint32_t hourTs, const HrRec &r)
    {
        hourTs -= hourTs % 3600;
        if (hrCount && hourTs <= hrLastHour) return false;
        if (hrCount) {
            uint32_t gaps = (hourTs - hrLastHour) / 3600 - 1;
            if (gaps >= (uint32_t) HR30_N) { hrHead = 0; hrCount = 0; gaps = 0; }
            HrRec g{0xffff, HR_GAP, HR_GAP};
            for (uint32_t i = 0; i < gaps; i++) hrPushRaw(g);
        }
        hrPushRaw(r);
        hrLastHour = hourTs;
        return true;
    }
    void hrPushRaw(const HrRec &r)
    {
        hr[hrHead] = r;
        hrHead = (uint16_t) ((hrHead + 1) % HR30_N);
        if (hrCount < HR30_N) hrCount++;
    }
    const HrRec &hrAt(int i) const { return hr[(hrHead - hrCount + i + HR30_N * 2) % HR30_N]; }
    uint32_t hrTsAt(int i) const { return hrLastHour - (uint32_t) (hrCount - 1 - i) * 3600u; }

    // v2.0.0-alpha.3: Top 100 table only; the 366 daily bests (period cards) and the blocks-found log stay
    void resetTop() { memset(top, 0, sizeof(top)); }

    // ---- resets (same semantics as BestStore: history reset keeps the all-time top entry)
    void resetShares(bool keepBest)
    {
        ShareRec keep = top[0];
        memset(days, 0, sizeof(days));
        memset(dayWorker, 0, sizeof(dayWorker));
        memset(dayUpMin, 0, sizeof(dayUpMin));
        memset(top, 0, sizeof(top));
        if (keepBest) top[0] = keep;
    }
};

// A/B copies in raw flash: header (magic, seq, len, crc) + Hist2
struct Hist2Hdr {
    uint32_t magic;
    uint32_t seq;
    uint32_t len;
    uint32_t crc;
};
static const uint32_t HIST2_HDR_MAGIC = 0x48445832; // 'HDX2'

inline uint32_t crc32(const void *data, size_t len, uint32_t crc = 0)
{
    const uint8_t *p = (const uint8_t *) data;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

// which copy to load (0 / 1, -1 = none valid). valid[] = header ok + crc ok
inline int hist2Pick(const Hist2Hdr *h, const bool *valid)
{
    if (valid[0] && valid[1]) return (int32_t) (h[1].seq - h[0].seq) > 0 ? 1 : 0;
    if (valid[0]) return 0;
    if (valid[1]) return 1;
    return -1;
}

// ---------------------------------------------------------------- schedule percentages (x100)
// v2: shares are stored as hundredths of a percent (16.66 % = 1666). Enabled pools are scaled so the
// total is exactly 10000; the LAST enabled pool takes the remainder (6 x 16.66 -> 5 x 16.66 + 16.70).
// - negative values count as 0, disabled pools get 0
// - if every enabled pool is 0 the share is split equally (remainder to the last one)
inline int normalizeCenti(const int *in, const bool *on, int n, int *out)
{
    int enabled = 0, last = -1;
    int64_t sum = 0;
    for (int i = 0; i < n; i++) {
        out[i] = 0;
        if (!on[i]) continue;
        enabled++;
        last = i;
        if (in[i] > 0) sum += in[i];
    }
    if (!enabled) return 0;
    int given = 0;
    if (sum == 0) {
        int each = 10000 / enabled;
        for (int i = 0; i < n; i++) if (on[i]) { out[i] = each; given += each; }
    } else if (sum == 10000) {
        for (int i = 0; i < n; i++) if (on[i] && in[i] > 0) { out[i] = in[i]; given += in[i]; }
    } else {
        // scale (floor) every pool but the last, the last enabled pool takes the rest
        for (int i = 0; i < n; i++) {
            if (!on[i] || in[i] <= 0 || i == last) continue;
            out[i] = (int) ((int64_t) in[i] * 10000 / sum);
            given += out[i];
        }
        if (in[last] <= 0) {
            // last pool asked for 0 %: give the remainder to the biggest share instead
            int big = -1;
            for (int i = 0; i < n; i++) if (out[i] > 0 && (big < 0 || out[i] > out[big])) big = i;
            if (big >= 0) { out[big] += 10000 - given; return enabled; }
        }
        out[last] = 10000 - given;
        return enabled;
    }
    // remainder (if any) to the last enabled pool that has a share
    int tail = -1;
    for (int i = 0; i < n; i++) if (out[i] > 0) tail = i;
    if (tail >= 0) out[tail] += 10000 - given;
    return enabled;
}

// like redistribute() (hc_core.h) but onto any total (v2: 10000 = 0.01 % steps for the job picker)
inline int redistributeTo(const int *preset, const bool *live, int n, int total, int *out)
{
    int64_t w[NUM_POOLS > 8 ? NUM_POOLS : 8];
    int cnt = 0;
    for (int i = 0; i < n; i++) {
        w[i] = (live[i] && preset[i] > 0) ? preset[i] : 0;
        if (w[i] > 0) cnt++;
    }
    if (!apportion(w, n, total, out)) return 0;
    return cnt;
}

// "16.66" / 16.66 / 17 -> 1666 / 1700 (rounded to 0.01, clamped 0..10000)
inline int centiFromDouble(double v)
{
    if (!(v > 0)) return 0;
    if (v >= 100) return 10000;
    return (int) lround(v * 100.0);
}

// ---------------------------------------------------------------- miner name
// hostname: letters, digits and '-', no leading / trailing '-', max 32 chars (RFC 1123 label <= 63)
inline bool sanitizeHostname(const char *in, char *out, size_t len)
{
    if (!out || len < 2) return false;
    size_t j = 0;
    bool dash = false;
    for (size_t i = 0; in && in[i] && j + 1 < len && j < 32; i++) {
        unsigned char c = (unsigned char) in[i];
        if (isalnum(c)) { out[j++] = (char) c; dash = false; }
        else if ((c == '-' || c == ' ' || c == '_' || c == '.') && j > 0 && !dash) { out[j++] = '-'; dash = true; }
    }
    while (j > 0 && out[j - 1] == '-') j--;
    out[j] = 0;
    return j > 0;
}

// miner name for the worker part: letters, digits, '-', '_' (max 24)
inline bool sanitizeMinerName(const char *in, char *out, size_t len)
{
    if (!out || !len) return false;
    size_t j = 0;
    for (size_t i = 0; in && in[i] && j + 1 < len && j < 24; i++) {
        unsigned char c = (unsigned char) in[i];
        if (isalnum(c) || c == '-' || c == '_') out[j++] = (char) c;
        else if (c == ' ' && j > 0) out[j++] = '-';
    }
    while (j > 0 && out[j - 1] == '-') j--;
    out[j] = 0;
    return j > 0;
}

// stratum user with the miner name: "wallet" -> "wallet.name". A user that already has a worker
// part ("wallet.worker") is left exactly as typed (no wallet.worker.name doubling). Empty name or
// user: unchanged.
inline void applyMinerName(const char *user, const char *name, char *out, size_t len)
{
    if (!out || !len) return;
    snprintf(out, len, "%s", user ? user : "");
    if (!user || !user[0] || !name || !name[0]) return;
    if (strchr(user, '.')) return;
    snprintf(out, len, "%s.%s", user, name);
}

// ---------------------------------------------------------------- auto reboot
static const int AUTOREBOOT_MAX_H = 5000;
inline int clampAutoRebootHours(int h) { return h <= 0 ? 0 : (h > AUTOREBOOT_MAX_H ? AUTOREBOOT_MAX_H : h); }
// due after `hours` of uptime (0 = off)
inline bool autoRebootDue(int hours, int64_t uptimeS) { return hours > 0 && uptimeS >= (int64_t) hours * 3600; }

// ---------------------------------------------------------------- LCD rotation
static const int ROT_SCREENS = 3; // stats, price, logo
inline int rotateNext(int cur) { return (cur + 1) % ROT_SCREENS; }

} // namespace hc
