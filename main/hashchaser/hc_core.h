// hcukOS (HashChaser) beta3 - pure logic helpers (no ESP-IDF dependencies, host unit-testable)
// SPDX-License-Identifier: GPL-3.0-or-later
// Part of a modified version of NerdOS / ESP-Miner-NerdQAxePlus (https://github.com/shufps/ESP-Miner-NerdQAxePlus)
#pragma once

#include <stdint.h>
#include <string.h>
#include <time.h>

namespace hc {

static const int NUM_SLOTS = 6;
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
    bool record(double diff, uint32_t ts, uint8_t pool, uint8_t slot, uint16_t worker = 0)
    {
        if (!(diff > 0)) return false;
        ShareRec r{diff, ts, pool, slot, worker};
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
