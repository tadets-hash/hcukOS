// hcukOS (HashChaser) beta3-beta5 - pure logic helpers (no ESP-IDF dependencies, host unit-testable)
// SPDX-License-Identifier: GPL-3.0-or-later
// Part of a modified version of NerdOS / ESP-Miner-NerdQAxePlus (https://github.com/shufps/ESP-Miner-NerdQAxePlus)
#pragma once

#include <stdint.h>
#include <string.h>
#include <time.h>

namespace hc {

static const int NUM_SLOTS = 6;
// v2 final (item 11): the NerdQAxe++ (BM1370, rev 5.1 / 6.1 / 5.1 Hydro) runs at most 4 pools, the NerdQX 6.
// Storage keeps all 6 slots, so settings of pools 5/6 survive and come back after a rollback.
#if defined(NERDQAXEPLUS2)
static const int MAX_POOLS_BOARD = 4;
#else
static const int MAX_POOLS_BOARD = 6;
#endif
static const int MAX_SCHEDULES = 8;

// ---------------------------------------------------------------- UK time
// days since 1970-01-01 for a civil date (Howard Hinnant's algorithm)
inline int64_t daysFromCivil(int y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned) (y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t) doe - 719468;
}

// weekday for days since epoch, 0 = Sunday
inline int weekdayFromDays(int64_t z)
{
    return (int) (z >= -4 ? (z + 4) % 7 : (z + 5) % 7 + 6);
}

inline void civilFromDays(int64_t z, int &y, unsigned &m, unsigned &d)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned) (z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t yy = (int64_t) yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = (int) (yy + (m <= 2));
}

// epoch seconds of the last Sunday of (year, month) at hourUtc:00 UTC
inline int64_t lastSundayUtc(int year, unsigned month, int hourUtc)
{
    // last day of month
    int64_t firstNext = (month == 12) ? daysFromCivil(year + 1, 1, 1) : daysFromCivil(year, month + 1, 1);
    int64_t last = firstNext - 1;
    int wd = weekdayFromDays(last);
    int64_t lastSun = last - wd;
    return lastSun * 86400 + (int64_t) hourUtc * 3600;
}

// Europe/London: BST (UTC+1) from last Sunday of March 01:00 UTC to last Sunday of October 01:00 UTC
inline bool ukIsBst(int64_t utc)
{
    int64_t days = utc >= 0 ? utc / 86400 : (utc - 86399) / 86400;
    int y; unsigned m, d;
    civilFromDays(days, y, m, d);
    return utc >= lastSundayUtc(y, 3, 1) && utc < lastSundayUtc(y, 10, 1);
}

struct LocalTime {
    int year;
    int month;
    int day;
    int wday;        // 0 = Sunday
    int minuteOfDay; // 0..1439
    bool bst;
};

inline LocalTime ukLocal(int64_t utc)
{
    LocalTime lt{};
    lt.bst = ukIsBst(utc);
    int64_t t = utc + (lt.bst ? 3600 : 0);
    int64_t days = t >= 0 ? t / 86400 : (t - 86399) / 86400;
    int64_t secs = t - days * 86400;
    int y; unsigned m, d;
    civilFromDays(days, y, m, d);
    lt.year = y; lt.month = (int) m; lt.day = (int) d;
    lt.wday = weekdayFromDays(days);
    lt.minuteOfDay = (int) (secs / 60);
    return lt;
}

// ---------------------------------------------------------------- schedules
// daysMask: bit0 = Sunday ... bit6 = Saturday. start == end means "all day".
// windows with end < start run overnight (the part after midnight belongs to the start day).
inline bool scheduleMatches(uint8_t daysMask, int startMin, int endMin, int wday, int minuteOfDay)
{
    if (startMin < 0 || startMin > 1439 || endMin < 0 || endMin > 1440) return false;
    if (startMin == endMin) return (daysMask >> wday) & 1;
    if (startMin < endMin) {
        return ((daysMask >> wday) & 1) && minuteOfDay >= startMin && minuteOfDay < endMin;
    }
    // overnight
    if (minuteOfDay >= startMin) return (daysMask >> wday) & 1;
    if (minuteOfDay < endMin) return (daysMask >> ((wday + 6) % 7)) & 1;
    return false;
}

// ---------------------------------------------------------------- split math

// error-diffusion dither: returns 0 (pool 1) or 1 (pool 2)
struct Dither {
    int32_t acc = 0;
    int pick(int permille0)
    {
        if (permille0 >= 1000) { acc = 0; return 0; }
        if (permille0 <= 0) { acc = 0; return 1; }
        acc += 1000 - permille0;
        if (acc >= 1000) { acc -= 1000; return 1; }
        return 0;
    }
};

inline int clampInt(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}


// ================================================================ beta2: percentage mode
static const int NUM_POOLS = NUM_SLOTS;
static const int RECHECK_DEFAULT_MIN = 15;

inline int clampRecheckMin(int m)
{
    if (m <= 0) return RECHECK_DEFAULT_MIN;
    return clampInt(m, 1, 240);
}

// Spread `total` units across n entries proportional to w[] (w >= 0) using the
// largest-remainder method, so the result sums to exactly `total` (when sum(w) > 0).
// Ties go to the lower index. Entries with w <= 0 get 0.
inline bool apportion(const int64_t *w, int n, int total, int *out)
{
    int64_t sum = 0;
    for (int i = 0; i < n; i++) { out[i] = 0; if (w[i] > 0) sum += w[i]; }
    if (sum <= 0 || total <= 0) return false;
    int given = 0;
    int64_t rem[NUM_POOLS > 8 ? NUM_POOLS : 8];
    for (int i = 0; i < n; i++) {
        if (w[i] <= 0) { rem[i] = -1; continue; }
        int64_t num = w[i] * (int64_t) total;
        out[i] = (int) (num / sum);
        rem[i] = num % sum;
        given += out[i];
    }
    while (given < total) {
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (rem[i] < 0) continue;
            if (best < 0 || rem[i] > rem[best]) best = i;
        }
        if (best < 0) break;
        out[best]++;
        rem[best] = -1; // each entry gets at most one extra unit
        given++;
    }
    return true;
}

// UI/API percentage normalisation: enabled pools are scaled so they sum to exactly 100.
// - negative values count as 0, disabled pools get 0
// - if every enabled pool is 0 the share is split equally between them
// - returns the number of enabled pools (0 = nothing to mine on; out[] all 0)
inline int normalizePercents(const int *in, const bool *on, int n, int *out)
{
    int64_t w[NUM_POOLS > 8 ? NUM_POOLS : 8];
    int enabled = 0;
    int64_t sum = 0;
    for (int i = 0; i < n; i++) {
        w[i] = (on[i] && in[i] > 0) ? in[i] : 0;
        if (on[i]) enabled++;
        sum += w[i];
    }
    if (enabled == 0) {
        for (int i = 0; i < n; i++) out[i] = 0;
        return 0;
    }
    if (sum == 0) {
        for (int i = 0; i < n; i++) w[i] = on[i] ? 1 : 0;
    }
    apportion(w, n, 100, out);
    return enabled;
}

// Offline-pool redistribution: the preset shares (percent or permille) of pools that are
// not live are handed to the live pools proportionally to their own preset share.
// out[] is in permille and sums to 1000 when at least one live pool has a share.
// Returns the number of live pools that received a share.
inline int redistribute(const int *preset, const bool *live, int n, int *outPermille)
{
    int64_t w[NUM_POOLS > 8 ? NUM_POOLS : 8];
    int cnt = 0;
    for (int i = 0; i < n; i++) {
        w[i] = (live[i] && preset[i] > 0) ? preset[i] : 0;
        if (w[i] > 0) cnt++;
    }
    if (!apportion(w, n, 1000, outPermille)) return 0;
    return cnt;
}

// Smooth weighted round-robin (nginx style): deterministic, spreads picks evenly and
// converges to exactly the requested weights. Returns -1 if no entry has weight > 0.
struct WeightedPicker {
    int32_t cur[NUM_POOLS > 8 ? NUM_POOLS : 8] = {0};
    void reset() { for (auto &c : cur) c = 0; }
    int pick(const int *w, int n)
    {
        int32_t total = 0;
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (w[i] <= 0) { cur[i] = 0; continue; }
            cur[i] += w[i];
            total += w[i];
            if (best < 0 || cur[i] > cur[best]) best = i;
        }
        if (best >= 0) cur[best] -= total;
        return best;
    }
};

// Per-connection failover / offline / recovery state machine (time in microseconds).
// Candidate 0 is the pool itself, 1.. are its backups (dedicated backup first).
struct ChannelFsm {
    enum Action : uint8_t {
        NONE = 0,
        SWITCH,        // switch to candidate `target`
        GO_OFFLINE,    // stop the connection, share is redistributed to the live pools
        PROBE_PRIMARY, // running on a backup: check if candidate 0 is reachable again
        PROBE_ALL      // offline: check candidates 0.. in order, wake on the first reachable one
    };

    int numCand = 0;
    int candIdx = 0;
    bool offline = false;
    bool everOk = false;
    int64_t lastOkUs = 0;
    int64_t switchUs = 0;
    int64_t offlineSinceUs = 0;
    int64_t lastProbeUs = 0;

    void reset(int n, int64_t now)
    {
        numCand = n; candIdx = 0; offline = false; everOk = false;
        lastOkUs = 0; switchUs = now; offlineSinceUs = 0; lastProbeUs = now;
    }

    void switchTo(int idx, int64_t now)
    {
        candIdx = numCand > 0 ? idx % numCand : 0;
        switchUs = now;
        lastProbeUs = now;
        offline = false;
    }

    void goOffline(int64_t now)
    {
        offline = true;
        offlineSinceUs = now;
        lastProbeUs = now;
    }

    // ok: connection has valid work. othersLive: at least one other active pool has valid work.
    Action step(int64_t now, bool ok, bool othersLive, int64_t failoverUs, int64_t recheckUs, int &target)
    {
        target = 0;
        if (numCand <= 0) return NONE;
        if (offline) {
            if (!othersLive) {
                // nobody left to absorb the share: wake up and keep trying ourselves
                return SWITCH;
            }
            if (now - lastProbeUs >= recheckUs) {
                lastProbeUs = now;
                return PROBE_ALL;
            }
            return NONE;
        }
        if (ok) {
            lastOkUs = now;
            everOk = true;
            if (candIdx != 0 && now - lastProbeUs >= recheckUs) {
                lastProbeUs = now;
                return PROBE_PRIMARY;
            }
            return NONE;
        }
        int64_t since = lastOkUs > switchUs ? lastOkUs : switchUs;
        if (now - since <= failoverUs) return NONE;
        if (candIdx + 1 < numCand) {
            target = candIdx + 1;
            return SWITCH;
        }
        if (othersLive) return GO_OFFLINE;
        // last candidate and nobody else is mining: cycle back to the pool itself
        if (numCand > 1) { target = 0; return SWITCH; }
        switchUs = now; // single candidate: stratum task keeps retrying, re-arm the timer
        return NONE;
    }
};

// pool status codes (API / UI / LCD)
enum PoolStatus : uint8_t {
    ST_IDLE = 0,        // not used by the current profile
    ST_CONNECTING = 1,  // starting up, no work yet
    ST_ONLINE = 2,
    ST_ON_BACKUP = 3,
    ST_OFFLINE = 4,     // down, failover pending (or nothing to redistribute to)
    ST_REDISTRIBUTED = 5
};

inline const char *poolStatusName(int st)
{
    switch (st) {
    case ST_CONNECTING: return "connecting";
    case ST_ONLINE: return "online";
    case ST_ON_BACKUP: return "on_backup";
    case ST_OFFLINE: return "offline";
    case ST_REDISTRIBUTED: return "redistributed";
    default: return "idle";
    }
}

// ---------------------------------------------------------------- best shares
struct ShareRec {
    double diff;
    uint32_t ts;   // unix seconds (0 = unknown)
    uint8_t pool;  // job channel (0 = pool 1, 1 = pool 2)
    uint8_t slot;  // configured slot index (0..5), 0xff unknown
    uint16_t worker; // beta4: WorkerTable index 1..BEST_WORKERS, 0 = unknown (was padding: old history stays valid)
    uint32_t uptime; // beta5: session uptime (s) of the miner when the share was found, 0 = unknown (older share)
    uint32_t rsv;    // beta5: reserved (keeps the record 24 bytes on every compiler)
};
static_assert(sizeof(ShareRec) == 24, "ShareRec layout is persisted in NVS");

// beta4 (version 1) record as stored in NVS, for the one-time migration
struct ShareRecV1 {
    double diff;
    uint32_t ts;
    uint8_t pool;
    uint8_t slot;
    uint16_t worker;
};
static_assert(sizeof(ShareRecV1) == 16, "beta4 ShareRec layout");

static const uint32_t BEST_MAGIC = 0x48434253; // 'HCBS'
static const uint32_t BEST_VERSION = 2;        // beta5: + uptime per record (v1 is migrated, uptime unknown)
static const int BEST_HOURS = 24;
static const int BEST_DAYS = 32;
static const int BEST_WEEKS = 53;
static const int BEST_TOP = 10;

struct BestStore {
    uint32_t magic;
    uint32_t version;
    ShareRec hourly[BEST_HOURS];
    ShareRec daily[BEST_DAYS];
    ShareRec weekly[BEST_WEEKS];
    ShareRec top[BEST_TOP]; // sorted desc
    ShareRec allTime;

    void reset()
    {
        memset(this, 0, sizeof(*this));
        magic = BEST_MAGIC;
        version = BEST_VERSION;
    }

    bool valid() const { return magic == BEST_MAGIC && version == BEST_VERSION; }

    // beta6: "Reset best-share history" clears windows + top table but keeps the all-time best
    // (only "Reset all-time best" clears that)
    void resetKeepAllTime(bool keep)
    {
        ShareRec at = allTime;
        reset();
        if (keep) allTime = at;
    }

    // v2.0.0-alpha.3: "Reset best shares" clears ONLY the Top Shares table: the period windows (hourly / daily /
    // weekly rings) and the all-time best stay
    void resetTop() { memset(top, 0, sizeof(top)); }

    static bool bucketUpdate(ShareRec *ring, int n, uint32_t period, const ShareRec &r)
    {
        uint32_t key = r.ts / period;
        ShareRec &b = ring[key % n];
        if (b.ts == 0 || b.ts / period != key || r.diff > b.diff) {
            b = r;
            return true;
        }
        return false;
    }

    // returns true if anything changed (caller marks dirty)
    bool record(double diff, uint32_t ts, uint8_t pool, uint8_t slot, uint16_t worker = 0, uint32_t uptime = 0,
                uint32_t tag = 0)
    {
        if (!(diff > 0)) return false;
        ShareRec r{diff, ts, pool, slot, worker, uptime, tag}; // v2: tag = coin + pool host (hc_v2.h shareTag)
        bool changed = false;
        if (diff > allTime.diff) { allTime = r; changed = true; }
        // top table
        if (diff > top[BEST_TOP - 1].diff) {
            int i = BEST_TOP - 1;
            while (i > 0 && top[i - 1].diff < diff) { top[i] = top[i - 1]; i--; }
            top[i] = r;
            changed = true;
        }
        if (ts >= 1700000000u) {
            changed |= bucketUpdate(hourly, BEST_HOURS, 3600, r);
            changed |= bucketUpdate(daily, BEST_DAYS, 86400, r);
            changed |= bucketUpdate(weekly, BEST_WEEKS, 604800, r);
        }
        return changed;
    }

    static void bestIn(const ShareRec *ring, int n, uint32_t now, uint32_t window, ShareRec &best)
    {
        for (int i = 0; i < n; i++) {
            const ShareRec &b = ring[i];
            if (b.ts == 0 || b.ts > now + 300) continue;
            if (now - b.ts > window) continue;
            if (b.diff > best.diff) best = b;
        }
    }

    // best share with timestamp inside [now - window, now] (bucket granularity)
    ShareRec bestWithin(uint32_t now, uint32_t window) const
    {
        ShareRec best{};
        bestIn(hourly, BEST_HOURS, now, window, best);
        if (window > 86400) bestIn(daily, BEST_DAYS, now, window, best);
        if (window > 31u * 86400) bestIn(weekly, BEST_WEEKS, now, window, best);
        for (int i = 0; i < BEST_TOP; i++) {
            if (top[i].ts && top[i].ts <= now + 300 && now - top[i].ts <= window && top[i].diff > best.diff) best = top[i];
        }
        return best;
    }
};

// beta5: a beta4 (version 1) history blob, same arrays with 16-byte records
struct BestStoreV1 {
    uint32_t magic;
    uint32_t version;
    ShareRecV1 hourly[BEST_HOURS];
    ShareRecV1 daily[BEST_DAYS];
    ShareRecV1 weekly[BEST_WEEKS];
    ShareRecV1 top[BEST_TOP];
    ShareRecV1 allTime;
    bool valid() const { return magic == BEST_MAGIC && version == 1; }
};

inline ShareRec shareFromV1(const ShareRecV1 &o)
{
    ShareRec r{o.diff, o.ts, o.pool, o.slot, o.worker, 0, 0};
    return r;
}

// migrate beta4 history: every record kept, uptime unknown (shown as "—")
inline void migrateBestV1(const BestStoreV1 &in, BestStore &out)
{
    out.reset();
    for (int i = 0; i < BEST_HOURS; i++) out.hourly[i] = shareFromV1(in.hourly[i]);
    for (int i = 0; i < BEST_DAYS; i++) out.daily[i] = shareFromV1(in.daily[i]);
    for (int i = 0; i < BEST_WEEKS; i++) out.weekly[i] = shareFromV1(in.weekly[i]);
    for (int i = 0; i < BEST_TOP; i++) out.top[i] = shareFromV1(in.top[i]);
    out.allTime = shareFromV1(in.allTime);
}

// beta5: every distinct record of the store (newest first) for the history export.
// Duplicates (the same share sits in several rings) are dropped. Returns the count.
inline int bestHistory(const BestStore &b, ShareRec *out, int max)
{
    int n = 0;
    auto add = [&](const ShareRec &r) {
        if (!(r.diff > 0)) return;
        for (int i = 0; i < n; i++)
            if (out[i].diff == r.diff && out[i].ts == r.ts) return;
        if (n < max) out[n++] = r;
    };
    add(b.allTime);
    for (int i = 0; i < BEST_TOP; i++) add(b.top[i]);
    for (int i = 0; i < BEST_HOURS; i++) add(b.hourly[i]);
    for (int i = 0; i < BEST_DAYS; i++) add(b.daily[i]);
    for (int i = 0; i < BEST_WEEKS; i++) add(b.weekly[i]);
    // newest first (insertion sort, n <= ~120)
    for (int i = 1; i < n; i++) {
        ShareRec k = out[i];
        int j = i - 1;
        while (j >= 0 && out[j].ts < k.ts) { out[j + 1] = out[j]; j--; }
        out[j + 1] = k;
    }
    return n;
}

// ---------------------------------------------------------------- beta5: alerts
// POSSIBLE BLOCK: a share at or above the network difficulty of its job. The firmware cannot know
// whether the pool accepted it as a block, so it is never called "block found".
// NEW BEST: a new all-time best, or (optional) a new best of the last 24 hours.
enum AlertType : uint8_t { ALERT_NONE = 0, ALERT_POSSIBLE_BLOCK = 1, ALERT_BEST_ALL = 2, ALERT_BEST_24H = 3, ALERT_TEST = 4 };
enum BestAlertMode : uint8_t { BEST_ALERT_OFF = 0, BEST_ALERT_ALLTIME = 1, BEST_ALERT_ALLTIME_24H = 2 };
static const uint32_t BEST24_MIN_GAP_S = 15 * 60; // at most one 24 h best alert per 15 minutes

struct AlertDecider {
    uint32_t last24hAlertTs = 0;
    // diff: share difficulty, netDiff: network difficulty of the job (0 = unknown)
    // prevAll: all-time best before this share, prev24: best of the last 24 h before it (0 = none)
    // returns the alert to raise (possible block wins over new best)
    int decide(double diff, double netDiff, double prevAll, double prev24, bool timeValid, uint32_t now,
               bool blockOn, int bestMode)
    {
        if (!(diff > 0)) return ALERT_NONE;
        if (blockOn && netDiff > 0 && diff >= netDiff) return ALERT_POSSIBLE_BLOCK;
        if (bestMode == BEST_ALERT_OFF) return ALERT_NONE;
        // the all-time best seeded from the stock counter can be 0 on a fresh device: the very first
        // share would always be a "new best", so require a previous best
        if (prevAll > 0 && diff > prevAll) return ALERT_BEST_ALL;
        if (bestMode == BEST_ALERT_ALLTIME_24H && timeValid && prev24 > 0 && diff > prev24) {
            if (last24hAlertTs && now - last24hAlertTs < BEST24_MIN_GAP_S) return ALERT_NONE;
            last24hAlertTs = now;
            return ALERT_BEST_24H;
        }
        return ALERT_NONE;
    }
};

// ---------------------------------------------------------------- beta5: quiet hours
// same window rules as schedules (start == end = all day, overnight windows belong to the start day)
inline bool quietActive(bool enabled, uint8_t days, int startMin, int endMin, bool timeValid, int wday, int minuteOfDay)
{
    if (!enabled || !timeValid) return false;
    return scheduleMatches(days, startMin, endMin, wday, minuteOfDay);
}

// ---------------------------------------------------------------- beta5: chart history
// one sample: total + per-pool hashrate in GH/s, temperatures in 0.1 degC
struct HistSample {
    uint32_t ts;       // unix seconds (0 = clock not synced yet)
    uint16_t total;    // GH/s
    uint16_t pool[NUM_SLOTS]; // GH/s per configured pool (slot)
    int16_t asic;      // 0.1 degC
    int16_t vr;        // 0.1 degC
    uint16_t rsv;      // keeps the size a multiple of 4
};
static_assert(sizeof(HistSample) == 24, "HistSample is 24 bytes");

// accumulates samples into the average of a fixed period (10-minute / hourly buckets)
struct HistAcc {
    uint32_t key = 0;  // ts / period of the bucket being filled (0 = empty)
    uint32_t n = 0;
    uint32_t total = 0;
    uint32_t pool[NUM_SLOTS] = {0};
    int32_t asic = 0, vr = 0;
    // adds s; when s starts a new period the finished bucket is written to `done` and true is returned
    bool add(const HistSample &s, uint32_t period, HistSample &done)
    {
        if (!s.ts) return false;
        uint32_t k = s.ts / period;
        bool flushed = false;
        if (n && k != key) {
            done.ts = key * period;
            done.total = (uint16_t) (total / n);
            for (int i = 0; i < NUM_SLOTS; i++) done.pool[i] = (uint16_t) (pool[i] / n);
            done.asic = (int16_t) (asic / (int32_t) n);
            done.vr = (int16_t) (vr / (int32_t) n);
            flushed = true;
            n = 0; total = 0; asic = 0; vr = 0;
            for (int i = 0; i < NUM_SLOTS; i++) pool[i] = 0;
        }
        key = k;
        n++;
        total += s.total;
        for (int i = 0; i < NUM_SLOTS; i++) pool[i] += s.pool[i];
        asic += s.asic;
        vr += s.vr;
        return flushed;
    }
};

// fixed-size ring of samples (storage supplied by the caller, e.g. PSRAM)
struct HistRing {
    HistSample *buf = nullptr;
    int cap = 0;
    int head = 0;  // next write position
    int count = 0;
    void init(HistSample *b, int c) { buf = b; cap = c; head = 0; count = 0; }
    void push(const HistSample &s)
    {
        if (!buf || cap <= 0) return;
        buf[head] = s;
        head = (head + 1) % cap;
        if (count < cap) count++;
    }
    // i = 0 oldest .. count-1 newest
    const HistSample &at(int i) const { return buf[(head - count + i + cap * 2) % cap]; }
};

// hourly ring persisted to NVS (7 days): GH/s only (temperatures stay in RAM). Records are one per
// hour in order; the timestamp of record i is lastHour - (count - 1 - i) * 3600. Missing hours
// (miner off) are stored as HOURLY_GAP so the ring stays contiguous in time.
static const int HOURLY_N = 168;
static const uint32_t HOURLY_MAGIC = 0x48434832; // 'HCH2'
static const uint16_t HOURLY_GAP = 0xffff;
struct HourlyRec {
    uint16_t total;
    uint16_t pool[NUM_SLOTS];
};
static_assert(sizeof(HourlyRec) == 14, "HourlyRec is 14 bytes");
struct HourlyStore {
    uint32_t magic;
    uint32_t lastHour; // unix seconds of the newest record's hour (0 = empty)
    uint16_t head;
    uint16_t count;
    HourlyRec rec[HOURLY_N];
    void reset() { memset(this, 0, sizeof(*this)); magic = HOURLY_MAGIC; }
    bool valid() const { return magic == HOURLY_MAGIC && head < HOURLY_N && count <= HOURLY_N; }
    void pushRaw(const HourlyRec &r)
    {
        rec[head] = r;
        head = (uint16_t) ((head + 1) % HOURLY_N);
        if (count < HOURLY_N) count++;
    }
    // hourTs: start of the hour (multiple of 3600). Older or equal hours are ignored.
    bool push(uint32_t hourTs, const HourlyRec &r)
    {
        if (hourTs % 3600) hourTs -= hourTs % 3600;
        if (count && hourTs <= lastHour) return false;
        if (count) {
            uint32_t gaps = (hourTs - lastHour) / 3600 - 1;
            if (gaps >= (uint32_t) HOURLY_N) { head = 0; count = 0; gaps = 0; }
            HourlyRec g;
            g.total = HOURLY_GAP;
            for (int i = 0; i < NUM_SLOTS; i++) g.pool[i] = HOURLY_GAP;
            for (uint32_t i = 0; i < gaps; i++) pushRaw(g);
        }
        pushRaw(r);
        lastHour = hourTs;
        return true;
    }
    const HourlyRec &at(int i) const { return rec[(head - count + i + HOURLY_N * 2) % HOURLY_N]; }
    uint32_t tsAt(int i) const { return lastHour - (uint32_t) (count - 1 - i) * 3600u; }
};

// decimate n points to at most maxOut by averaging consecutive groups; returns the group size
inline int histStride(int n, int maxOut) { return n <= maxOut || maxOut <= 0 ? 1 : (n + maxOut - 1) / maxOut; }

// block odds (also computed by the web UI): probability of at least one block in `seconds` for a
// hashrate (H/s) against a network difficulty: 1 - exp(-h * t / (D * 2^32))
inline double blockChance(double hashesPerSec, double netDiff, double seconds)
{
    if (!(hashesPerSec > 0) || !(netDiff > 0) || !(seconds > 0)) return 0;
    double lambda = hashesPerSec * seconds / (netDiff * 4294967296.0);
    // 1 - e^-x, accurate for small x
    if (lambda < 1e-6) return lambda - lambda * lambda / 2;
    return 1.0 - __builtin_exp(-lambda);
}

// beta4: worker names of the best shares. Only the worker part of the stratum user (after the
// last '.') is ever stored or shown - never the wallet / address. "" = no worker name.
static const int BEST_WORKERS = 16;
static const int WORKER_LEN = 32;
static const uint32_t WORKER_MAGIC = 0x48435752; // 'HCWR'

inline void workerPart(const char *user, char *out, size_t len)
{
    if (!out || !len) return;
    out[0] = 0;
    if (!user) return;
    const char *dot = strrchr(user, '.');
    if (!dot || !dot[1]) return;
    size_t n = strlen(dot + 1);
    if (n >= len) n = len - 1;
    memcpy(out, dot + 1, n);
    out[n] = 0;
}

struct WorkerTable {
    uint32_t magic;
    char name[BEST_WORKERS][WORKER_LEN];

    void reset()
    {
        memset(this, 0, sizeof(*this));
        magic = WORKER_MAGIC;
    }
    bool valid() const { return magic == WORKER_MAGIC; }

    const char *get(uint16_t idx) const
    {
        return (idx >= 1 && idx <= BEST_WORKERS) ? name[idx - 1] : "";
    }

    static bool used(const BestStore &st, uint16_t idx, const uint16_t *pinned, int nPinned)
    {
        for (int i = 0; i < nPinned; i++)
            if (pinned[i] == idx) return true;
        const ShareRec *rings[5] = {st.hourly, st.daily, st.weekly, st.top, &st.allTime};
        const int ns[5] = {BEST_HOURS, BEST_DAYS, BEST_WEEKS, BEST_TOP, 1};
        for (int r = 0; r < 5; r++)
            for (int i = 0; i < ns[r]; i++)
                if (rings[r][i].diff > 0 && rings[r][i].worker == idx) return true;
        return false;
    }

    // index (1..) of `worker` (already the worker part), added if needed; an entry no record /
    // pinned channel refers to is reused when the table is full. 0 = "" or no room.
    uint16_t intern(const char *worker, const BestStore &st, const uint16_t *pinned, int nPinned, bool *changed)
    {
        if (!worker || !worker[0]) return 0;
        for (int i = 0; i < BEST_WORKERS; i++)
            if (name[i][0] && strncmp(name[i], worker, WORKER_LEN - 1) == 0) return (uint16_t) (i + 1);
        int slot = -1;
        for (int i = 0; i < BEST_WORKERS && slot < 0; i++)
            if (!name[i][0]) slot = i;
        for (int i = 0; i < BEST_WORKERS && slot < 0; i++)
            if (!used(st, (uint16_t) (i + 1), pinned, nPinned)) slot = i;
        if (slot < 0) return 0;
        strncpy(name[slot], worker, WORKER_LEN - 1);
        name[slot][WORKER_LEN - 1] = 0;
        if (changed) *changed = true;
        return (uint16_t) (slot + 1);
    }
};

// ---------------------------------------------------------------- boot-loop guard (beta2, from the beta1 field report)
// Every boot increments a counter in NVS; it is cleared once the miner has run healthily for
// BOOTGUARD_STABLE_US. When the counter reaches BOOTGUARD_LIMIT (3 resets/hangs in a row that never
// got 60 s of healthy uptime) the multi-pool manager and schedules are switched off and the miner
// boots stock-like ("safe mode").
static const int BOOTGUARD_LIMIT = 3;
static const int64_t BOOTGUARD_STABLE_US = 60LL * 1000000LL;
// the stratum manager mutex is only ever held for short, non-blocking sections; not getting it for
// this long means a deadlock (the beta1 bug), so the guard forces safe mode and restarts.
static const int64_t LOCK_STUCK_US = 120LL * 1000000LL;

enum SafeReason : uint8_t {
    SAFE_NONE = 0,
    SAFE_BOOTLOOP = 1, // repeated early resets
    SAFE_BUTTON = 2,   // button 1 held at power-up: hcukOS settings cleared
    SAFE_DEADLOCK = 3, // stratum manager lock stuck, forced restart
    SAFE_API = 4,      // cleared from the recovery page / API
    SAFE_HANG = 5      // start-up never reached the web server / system task stalled: forced restart
};

inline const char *safeReasonName(int r)
{
    switch (r) {
    case SAFE_BOOTLOOP: return "boot-loop";
    case SAFE_BUTTON: return "button";
    case SAFE_DEADLOCK: return "deadlock";
    case SAFE_API: return "recovery";
    case SAFE_HANG: return "hang";
    default: return "";
    }
}

// counter value to store at boot (saturating) and whether this boot must enter safe mode
inline uint8_t bootGuardNext(uint8_t stored) { return stored >= 250 ? 250 : (uint8_t) (stored + 1); }
inline bool bootGuardTrip(uint8_t afterIncrement) { return afterIncrement >= BOOTGUARD_LIMIT; }

// healthy = enough uptime and (if a pool manager exists) its lock was free recently
struct HealthGate {
    bool marked = false;
    // returns true exactly once, when the boot counter should be cleared
    // (beta3: only once the web server is up as well)
    bool step(int64_t uptimeUs, bool lockFreeRecently, bool webUp = true)
    {
        if (marked || uptimeUs < BOOTGUARD_STABLE_US || !lockFreeRecently || !webUp) return false;
        marked = true;
        return true;
    }
};

// deadlock detector for a mutex that is polled with trylock
struct LockWatch {
    int64_t lastFreeUs = 0;
    void init(int64_t now) { lastFreeUs = now; }
    // returns true when the lock has not been obtainable for LOCK_STUCK_US
    bool step(int64_t now, bool gotLock)
    {
        if (gotLock) lastFreeUs = now;
        return now - lastFreeUs >= LOCK_STUCK_US;
    }
    bool freeWithin(int64_t now, int64_t us) const { return now - lastFreeUs <= us; }
};

// beta3: start-up / liveness watchdog (polled by the guard task)
//  - the web server must be started within BOOT_WEB_DEADLINE_US of boot (it starts before the
//    WiFi connection is waited for, so this does not depend on the network)
//  - once the system task runs, its heartbeat must not stall for SYS_STALL_US
//  - the LVGL task heartbeat stalling for LVGL_STALL_US after the display came up is a display
//    fault: reported once (mining and web keep running, next boot uses the stock display theme)
static const int64_t BOOT_WEB_DEADLINE_US = 90LL * 1000000LL;
static const int64_t SYS_STALL_US = 300LL * 1000000LL;
static const int64_t LVGL_STALL_US = 60LL * 1000000LL;

struct BootWatch {
    enum Action { NONE = 0, RESTART_NO_WEB = 1, RESTART_SYS_STALL = 2, DISPLAY_FAULT = 3 };
    bool displayFaultReported = false;
    // sysHbUs / lvglHbUs: 0 = task not running (yet)
    int step(int64_t now, bool webUp, int64_t sysHbUs, bool displayUp, int64_t lvglHbUs)
    {
        if (!webUp && now >= BOOT_WEB_DEADLINE_US) return RESTART_NO_WEB;
        if (sysHbUs > 0 && now - sysHbUs >= SYS_STALL_US) return RESTART_SYS_STALL;
        if (displayUp && !displayFaultReported && lvglHbUs > 0 && now - lvglHbUs >= LVGL_STALL_US) {
            displayFaultReported = true;
            return DISPLAY_FAULT;
        }
        return NONE;
    }
};

// display init crash policy: after 2+ boots in a row that died during the display init, skip the
// display on two boots out of three (WiFi / web / mining keep running), retry on every 3rd
inline bool displaySkip(uint8_t crashes) { return crashes >= 2 && (crashes % 3) != 0; }

} // namespace hc
