// HashChaser beta1 - pure logic helpers (no ESP-IDF dependencies, host unit-testable)
// SPDX-License-Identifier: GPL-3.0-or-later
// Part of a modified version of NerdOS / ESP-Miner-NerdQAxePlus (https://github.com/shufps/ESP-Miner-NerdQAxePlus)
#pragma once

#include <stdint.h>
#include <string.h>
#include <time.h>

namespace hc {

static const int NUM_SLOTS = 6;
static const int MAX_BACKUPS = 4;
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
// share (per mille) of jobs for pool 1 so that it receives lockGh of totalGh
inline int lockedSharePermille(double lockGh, double totalGh)
{
    if (lockGh <= 0.0) return 1000; // unknown lock: everything stays on pool 1 (safe default)
    if (totalGh <= 0.0 || totalGh <= lockGh) return 1000;
    double p = lockGh / totalGh * 1000.0 + 0.5;
    if (p < 0) p = 0;
    if (p > 1000) p = 1000;
    return (int) p;
}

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

// ---------------------------------------------------------------- best shares
struct ShareRec {
    double diff;
    uint32_t ts;   // unix seconds (0 = unknown)
    uint8_t pool;  // job channel (0 = pool 1, 1 = pool 2)
    uint8_t slot;  // configured slot index (0..5), 0xff unknown
    uint16_t pad;
};

static const uint32_t BEST_MAGIC = 0x48434253; // 'HCBS'
static const uint32_t BEST_VERSION = 1;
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
    bool record(double diff, uint32_t ts, uint8_t pool, uint8_t slot)
    {
        if (!(diff > 0)) return false;
        ShareRec r{diff, ts, pool, slot, 0};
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

} // namespace hc
