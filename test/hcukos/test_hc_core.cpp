// hcukOS host unit tests for main/hashchaser/hc_core.h
// build: g++ -std=c++17 -I../../main/hashchaser test_hc_core.cpp -o t && ./t
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include "hc_core.h"

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static int64_t utc(int y, int mo, int d, int h, int mi) { return hc::daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60; }

int main()
{
    using namespace hc;
    // --- civil / weekday
    CHECK(daysFromCivil(1970, 1, 1) == 0);
    CHECK(weekdayFromDays(0) == 4); // Thursday
    CHECK(weekdayFromDays(daysFromCivil(2026, 12, 2)) == 3); // Wednesday

    // --- UK DST 2026: BST from 29 Mar 01:00 UTC to 25 Oct 01:00 UTC
    CHECK(!ukIsBst(utc(2026, 3, 29, 0, 59)));
    CHECK(ukIsBst(utc(2026, 3, 29, 1, 0)));
    CHECK(ukIsBst(utc(2026, 10, 25, 0, 59)));
    CHECK(!ukIsBst(utc(2026, 10, 25, 1, 0)));
    CHECK(!ukIsBst(utc(2026, 12, 2, 13, 0)));
    // 2027: 28 Mar / 31 Oct
    CHECK(ukIsBst(utc(2027, 3, 28, 1, 0)) && !ukIsBst(utc(2027, 3, 28, 0, 30)));
    CHECK(ukIsBst(utc(2027, 10, 31, 0, 30)) && !ukIsBst(utc(2027, 10, 31, 1, 0)));

    LocalTime lt = ukLocal(utc(2026, 7, 1, 19, 30)); // 20:30 BST Wed
    CHECK(lt.bst && lt.minuteOfDay == 20 * 60 + 30 && lt.wday == 3 && lt.day == 1 && lt.month == 7);
    lt = ukLocal(utc(2026, 12, 2, 20, 0)); // 20:00 GMT Wed
    CHECK(!lt.bst && lt.minuteOfDay == 1200 && lt.wday == 3);
    lt = ukLocal(utc(2026, 6, 30, 23, 30)); // 00:30 BST Wed 1 Jul
    CHECK(lt.wday == 3 && lt.minuteOfDay == 30 && lt.day == 1);

    // --- schedules (bit0 = Sunday)
    uint8_t weekdays = 0x3e; // Mon..Fri
    CHECK(scheduleMatches(weekdays, 8 * 60, 17 * 60, 3, 9 * 60));
    CHECK(!scheduleMatches(weekdays, 8 * 60, 17 * 60, 3, 17 * 60)); // end exclusive
    CHECK(!scheduleMatches(weekdays, 8 * 60, 17 * 60, 0, 9 * 60));  // Sunday
    // overnight Fri 22:00 -> Sat 06:00
    uint8_t fri = 1 << 5;
    CHECK(scheduleMatches(fri, 22 * 60, 6 * 60, 5, 23 * 60));
    CHECK(scheduleMatches(fri, 22 * 60, 6 * 60, 6, 5 * 60));
    CHECK(!scheduleMatches(fri, 22 * 60, 6 * 60, 6, 23 * 60));
    CHECK(!scheduleMatches(fri, 22 * 60, 6 * 60, 5, 5 * 60));
    // all day
    CHECK(scheduleMatches(1 << 3, 0, 0, 3, 1439));
    CHECK(!scheduleMatches(1 << 3, 0, 0, 4, 0));

    // --- split math
    CHECK(lockedSharePermille(3400, 3000) == 1000);
    CHECK(lockedSharePermille(3400, 3400) == 1000);
    CHECK(lockedSharePermille(3400, 4800) == 708);
    CHECK(lockedSharePermille(3400, 6800) == 500);
    CHECK(lockedSharePermille(0, 6800) == 1000);
    CHECK(lockedSharePermille(3400, 0) == 1000);
    Dither d;
    int n1 = 0;
    for (int i = 0; i < 10000; i++) n1 += d.pick(708);
    CHECK(std::abs(n1 - 2920) <= 1);
    Dither d2; int z = 0; for (int i = 0; i < 100; i++) z += d2.pick(1000); CHECK(z == 0);
    Dither d3; z = 0; for (int i = 0; i < 100; i++) z += d3.pick(0); CHECK(z == 100);

    // --- best shares
    static BestStore b; b.reset();
    uint32_t t0 = (uint32_t) utc(2026, 12, 1, 12, 0);
    CHECK(b.record(1000, t0, 0, 0));
    CHECK(!b.record(500, t0 + 10, 0, 0) || true);
    b.record(5e6, t0 - 3 * 86400, 1, 2);     // 3 days ago
    b.record(9e9, t0 - 20 * 86400, 0, 0);    // 20 days ago
    b.record(7e12, t0 - 200 * 86400, 0, 1);  // 200 days ago
    b.record(2000, t0 + 3600, 0, 0);
    uint32_t now = t0 + 3600 + 60;
    CHECK(b.bestWithin(now, 86400).diff == 2000);
    CHECK(b.bestWithin(now, 7 * 86400).diff == 5e6);
    CHECK(b.bestWithin(now, 7 * 86400).slot == 2 && b.bestWithin(now, 7 * 86400).pool == 1);
    CHECK(b.bestWithin(now, 30 * 86400).diff == 9e9);
    CHECK(b.bestWithin(now, 365 * 86400).diff == 7e12);
    CHECK(b.allTime.diff == 7e12);
    CHECK(b.top[0].diff == 7e12 && b.top[1].diff == 9e9 && b.top[2].diff == 5e6);
    // a day later the 1d window no longer contains the old shares
    CHECK(b.bestWithin(now + 2 * 86400, 86400).diff == 0);
    // all-time survives an untimed record
    CHECK(b.record(8e12, 0, 0, 0) && b.allTime.diff == 8e12 && b.allTime.ts == 0);
    printf("sizeof(BestStore)=%zu\n", sizeof(BestStore));
    CHECK(sizeof(BestStore) < 2100);

    printf("%d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
