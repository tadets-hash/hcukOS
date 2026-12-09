// hcukOS v2.0.0-alpha.1 host tests: block-found alert fix (fake block at network difficulty),
// long history (daily bests, windows, top 100, blocks, hosts, 30 d hourly), A/B pick + crc,
// 2-decimal schedule percentages (exact 100.00 total), miner name, auto reboot, LCD rotation.
// g++ -std=c++17 -Imain/hashchaser test/hcukos/test_hc_v2.cpp -o /tmp/tv2 && /tmp/tv2
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "hc_v2.h"

using namespace hc;
static int g_ok = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_ok++; else { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static ShareRec rec(double d, uint32_t ts, uint32_t tag = 0)
{
    ShareRec r{};
    r.diff = d; r.ts = ts; r.rsv = tag; r.slot = 0;
    return r;
}

static void testBlockAlert()
{
    // BTC-like: difficulty 1 at 0x1d00ffff
    CHECK(fabs(netDiffFromBits(0x1d00ffff) - 1.0) < 1e-6);
    // AUR-like small coin: network difficulty 65536 (far below 1e9)
    uint32_t nbits = 0x1b00ffff;
    double net = netDiffFromBits(nbits);
    CHECK(fabs(net - 65536.0) < 1.0);
    double share = net * 1.01; // fake block: just above the network difficulty
    // old code: diff > 1e9 ? net : 0 -> 0 -> never a possible block
    double oldNet = share > 1e9 ? net : 0;
    AlertDecider d0;
    CHECK(d0.decide(share, oldNet, 1e12, 0, true, 1765000000, true, BEST_ALERT_ALLTIME) != ALERT_POSSIBLE_BLOCK);
    // v2: the job's network difficulty is always passed
    double newNet = alertNetDiff(share, nbits);
    CHECK(newNet == net);
    AlertDecider d1;
    CHECK(d1.decide(share, newNet, 1e12, 0, true, 1765000000, true, BEST_ALERT_ALLTIME) == ALERT_POSSIBLE_BLOCK);
    CHECK(isPossibleBlock(share, newNet));
    CHECK(!isPossibleBlock(net * 0.99, newNet));
    CHECK(alertCandidate(share, newNet, 1e12, 1e12)); // reaches the alert path although far below the best
    CHECK(!alertCandidate(net * 0.5, newNet, 1e12, 1e12));
    // block alert off: nothing
    AlertDecider d2;
    CHECK(d2.decide(share, newNet, 1e12, 0, true, 1765000000, false, BEST_ALERT_OFF) == ALERT_NONE);
    // simulated block (firmware v2SimulateBlock): 1.01e6 vs 1e6
    AlertDecider d3;
    CHECK(d3.decide(1.01e6, 1e6, 1e8, 0, true, 1765000000, true, BEST_ALERT_ALLTIME) == ALERT_POSSIBLE_BLOCK);
}

static void testTags()
{
    uint32_t t = shareTag(8, 3);
    ShareRec r = rec(5, 1765000000, t);
    CHECK(shareHasCoin(r));
    CHECK(shareCoin(r) == 8);
    CHECK(shareHost(r) == 3);
    ShareRec old = rec(5, 1765000000, 0); // recorded before v2
    CHECK(!shareHasCoin(old));
    CHECK(shareHost(old) == 0);
    ShareRec unk = rec(5, 1765000000, shareTag(255, 0)); // coin unknown -> not recorded
    CHECK(!shareHasCoin(unk));
}

static Hist2 *newHist()
{
    Hist2 *h = new Hist2();
    h->reset();
    return h;
}

static void testDays()
{
    Hist2 *h = newHist();
    CHECK(h->valid());
    const uint32_t DAY = 86400;
    uint32_t now = 1765195200; // 2025-12-08 12:00 UTC (UK winter = UTC)
    // one share per day for 400 days, diff = day index (older = smaller)
    for (int i = 399; i >= 0; i--) h->dayRecord(1000.0 + (399 - i), now - (uint32_t) i * DAY, 0, 1, 1);
    // today
    CHECK(h->bestDays(now, 1).diff == 1399.0);
    // a better share earlier today replaces, a worse one does not
    CHECK(h->dayRecord(5000, now - 3600, 1, 2, 2));
    CHECK(!h->dayRecord(10, now - 60, 1, 2, 2));
    CHECK(h->bestDays(now, 1).diff == 5000);
    // 7 days without today's best: put a big one 6 days ago and one 7 days ago
    h->dayRecord(9000, now - 6 * DAY, 0, 1, 1);
    h->dayRecord(9500, now - 7 * DAY, 0, 1, 1);
    CHECK(h->bestDays(now, 7).diff == 9000);
    CHECK(h->bestDays(now, 8).diff == 9500);
    // windows 30 .. 330 and one year (365) only see the last 366-day ring
    h->dayRecord(20000, now - 200 * DAY, 0, 1, 1);
    CHECK(h->bestDays(now, 180).diff == 9500);
    CHECK(h->bestDays(now, 210).diff == 20000);
    CHECK(h->bestDays(now, 365).diff == 20000);
    // the ring overwrote days older than 366: day 399 back (diff 1000) is gone
    bool found1000 = false;
    for (int i = 0; i < DAYS_N; i++) if (h->days[i].diff == 1000.0) found1000 = true;
    CHECK(!found1000);
    // future-dated records are ignored by the windows
    h->dayRecord(1e9, now + 2 * DAY, 0, 1, 1);
    CHECK(h->bestDays(now, 365).diff == 20000);
    // no clock
    CHECK(h->bestDays(0, 7).diff == 0);
    CHECK(!h->dayRecord(5, 1000, 0, 0, 0));
    // UK calendar day: 23:30 and 00:30 BST (summer) are different days
    Hist2 *s = newHist();
    uint32_t bst2330 = 1752013800; // 2025-07-08 22:30 UTC = 23:30 BST
    s->dayRecord(10, bst2330, 0, 0, 0);
    s->dayRecord(20, bst2330 + 3600, 0, 0, 0); // 00:30 BST next day
    CHECK(s->bestDays(bst2330 + 3600, 1).diff == 20);
    CHECK(s->bestDays(bst2330 + 3600, 2).diff == 20);
    CHECK(ukDayKey(bst2330) + 1 == ukDayKey(bst2330 + 3600));
    delete s;
    delete h;
}

static void testTop()
{
    Hist2 *h = newHist();
    for (int i = 1; i <= 250; i++) h->topRecord(rec((double) ((i * 37) % 250 + 1), 1765000000 + i));
    CHECK(h->topCount() == 100);
    bool sorted = true;
    for (int i = 1; i < TOP_N; i++) if (h->top[i].diff > h->top[i - 1].diff) sorted = false;
    CHECK(sorted);
    CHECK(h->top[0].diff == 250);
    CHECK(h->top[99].diff == 151);
    CHECK(!h->topRecord(rec(100, 1765009999)));     // below the 100th
    CHECK(!h->topRecord(h->top[5]));                 // same share twice
    // reset keeps the all-time best, clears days
    h->dayRecord(5, 1765000000, 0, 0, 0);
    h->resetShares(true);
    CHECK(h->topCount() == 1 && h->top[0].diff == 250);
    h->resetShares(false);
    CHECK(h->topCount() == 0);
    delete h;
}

static void testBlocks()
{
    Hist2 *h = newHist();
    for (int i = 0; i < 40; i++) {
        BlockRec b{};
        b.diff = 1e6 + i; b.netDiff = 1e6; b.ts = 1765000000 + i; b.height = 100 + i;
        h->blockAdd(b);
    }
    CHECK(h->blockCount() == BLOCKS_N);
    CHECK(h->blockTotal == 40);
    CHECK(h->blockAt(0).height == 139); // newest first
    CHECK(h->blockAt(BLOCKS_N - 1).height == 108);
    delete h;
}

static void testHosts()
{
    Hist2 *h = newHist();
    bool ch = false;
    uint8_t a = h->hostIntern("Pool.FenixPool.io", nullptr, 0, &ch);
    CHECK(a == 1 && ch);
    ch = false;
    CHECK(h->hostIntern("pool.fenixpool.io", nullptr, 0, &ch) == 1 && !ch);
    CHECK(!strcmp(h->host(1), "pool.fenixpool.io"));
    char nm[32];
    for (int i = 0; i < 20; i++) { snprintf(nm, sizeof(nm), "h%d.example", i); h->hostIntern(nm); }
    // table full: unused entries were recycled; a host still used by a record is kept
    Hist2 *u = newHist();
    for (int i = 0; i < HOSTS_N; i++) { snprintf(nm, sizeof(nm), "u%d", i); u->hostIntern(nm); }
    u->topRecord(rec(9, 1765000000, shareTag(1, 1))); // host 1 in use
    uint8_t pinned[1] = {2};                          // host 2 pinned by the NVS rings
    uint8_t n = u->hostIntern("new.host", pinned, 1);
    CHECK(n == 3);
    CHECK(!strcmp(u->host(1), "u0"));
    CHECK(!strcmp(u->host(3), "new.host"));
    CHECK(h->hostIntern("") == 0);
    delete u;
    delete h;
}

static void testHourly()
{
    Hist2 *h = newHist();
    uint32_t t0 = 1765000800; // not on the hour
    CHECK(h->hrPush(t0, HrRec{500, 600, 550}));
    CHECK(!h->hrPush(t0 + 10, HrRec{1, 1, 1}));          // same hour
    CHECK(h->hrPush(t0 + 3 * 3600, HrRec{510, 610, 560})); // 2 gap hours
    CHECK(h->hrCount == 4);
    CHECK(h->hrAt(1).total == 0xffff && h->hrAt(1).asic == HR_GAP);
    CHECK(h->hrTsAt(3) == (t0 - t0 % 3600) + 3 * 3600);
    for (int i = 0; i < 1000; i++) h->hrPush(t0 + (4 + i) * 3600, HrRec{(uint16_t) i, 0, 0});
    CHECK(h->hrCount == HR30_N);
    CHECK(h->hrAt(HR30_N - 1).total == 999);
    CHECK(h->hrAt(0).total == 999 - (HR30_N - 1));
    // a 40-day gap restarts the ring
    CHECK(h->hrPush(h->hrLastHour + 40u * 86400u, HrRec{7, 8, 9}));
    CHECK(h->hrCount == 1 && h->hrAt(0).total == 7);
    CHECK(h->valid());
    delete h;
}

static void testAB()
{
    Hist2Hdr hd[2]{};
    bool v[2] = {true, true};
    hd[0].seq = 5; hd[1].seq = 6;
    CHECK(hist2Pick(hd, v) == 1);
    hd[0].seq = 7;
    CHECK(hist2Pick(hd, v) == 0);
    hd[0].seq = 0xffffffffu; hd[1].seq = 0; // wrap
    CHECK(hist2Pick(hd, v) == 1);
    v[1] = false;
    CHECK(hist2Pick(hd, v) == 0);
    v[0] = false;
    CHECK(hist2Pick(hd, v) == -1);
    CHECK(crc32("123456789", 9) == 0xCBF43926u);
    CHECK(sizeof(Hist2) + sizeof(Hist2Hdr) <= 0x4000); // fits one 16 KB copy
    printf("Hist2 = %zu bytes\n", sizeof(Hist2));
}

static int sum(const int *o, int n) { int s = 0; for (int i = 0; i < n; i++) s += o[i]; return s; }

static void testCenti()
{
    int in[6], out[6];
    bool on[6] = {true, true, true, true, true, true};
    for (int i = 0; i < 6; i++) in[i] = 1666;
    normalizeCenti(in, on, 6, out);
    CHECK(sum(out, 6) == 10000);
    CHECK(out[0] == 1666 && out[4] == 1666 && out[5] == 1670);
    // 33.33 x 3
    bool on3[6] = {true, true, true, false, false, false};
    for (int i = 0; i < 3; i++) in[i] = 3333;
    normalizeCenti(in, on3, 6, out);
    CHECK(sum(out, 6) == 10000 && out[2] == 3334 && out[3] == 0);
    // exact 100.00 kept as typed
    int ex[6] = {2525, 2525, 4950, 0, 0, 0};
    normalizeCenti(ex, on3, 6, out);
    CHECK(out[0] == 2525 && out[1] == 2525 && out[2] == 4950);
    // all zero -> equal split
    int z[6] = {0};
    normalizeCenti(z, on, 6, out);
    CHECK(sum(out, 6) == 10000 && out[5] == 1670);
    // last pool 0 %: remainder to the biggest
    int l0[6] = {5000, 3000, 0, 0, 0, 0};
    normalizeCenti(l0, on3, 6, out);
    CHECK(sum(out, 6) == 10000 && out[2] == 0);
    // disabled pools get nothing
    bool off[6] = {false};
    CHECK(normalizeCenti(ex, off, 6, out) == 0 && sum(out, 6) == 0);
    // parse
    CHECK(centiFromDouble(16.66) == 1666);
    CHECK(centiFromDouble(16.665) == 1667 || centiFromDouble(16.665) == 1666);
    CHECK(centiFromDouble(17) == 1700);
    CHECK(centiFromDouble(-1) == 0 && centiFromDouble(250) == 10000);
    // redistribution onto 10000 when a pool is down
    int pre[6] = {1666, 1666, 1666, 1666, 1666, 1670};
    bool live[6] = {true, true, false, true, true, true};
    int eff[6];
    redistributeTo(pre, live, 6, 10000, eff);
    CHECK(sum(eff, 6) == 10000 && eff[2] == 0);
}

static void testMinerName()
{
    char o[64];
    CHECK(sanitizeMinerName("Tabit", o, sizeof(o)) && !strcmp(o, "Tabit"));
    CHECK(sanitizeMinerName("my rig #1!", o, sizeof(o)) && !strcmp(o, "my-rig-1"));
    CHECK(!sanitizeMinerName("!!!", o, sizeof(o)));
    CHECK(sanitizeMinerName("abcdefghijklmnopqrstuvwxyz0123", o, sizeof(o)) && strlen(o) == 24);
    CHECK(sanitizeHostname("Tabit_Q.x", o, sizeof(o)) && !strcmp(o, "Tabit-Q-x"));
    CHECK(sanitizeHostname("--a  b--", o, sizeof(o)) && !strcmp(o, "a-b"));
    CHECK(!sanitizeHostname("", o, sizeof(o)));
    applyMinerName("bc1qwallet", "Tabit", o, sizeof(o));
    CHECK(!strcmp(o, "bc1qwallet.Tabit"));
    applyMinerName("bc1qwallet.rig2", "Tabit", o, sizeof(o)); // already has a worker: as typed
    CHECK(!strcmp(o, "bc1qwallet.rig2"));
    applyMinerName("bc1qwallet", "", o, sizeof(o));
    CHECK(!strcmp(o, "bc1qwallet"));
    applyMinerName("", "Tabit", o, sizeof(o));
    CHECK(!strcmp(o, ""));
}

static void testAutoReboot()
{
    CHECK(clampAutoRebootHours(0) == 0 && clampAutoRebootHours(-3) == 0);
    CHECK(clampAutoRebootHours(1) == 1 && clampAutoRebootHours(9999) == 5000);
    CHECK(!autoRebootDue(0, 1000000000));
    CHECK(!autoRebootDue(24, 24 * 3600 - 1));
    CHECK(autoRebootDue(24, 24 * 3600));
    CHECK(autoRebootDue(5000, 5000LL * 3600));
    CHECK(rotateNext(0) == 1 && rotateNext(2) == 0);
}

int main()
{
    testBlockAlert();
    testTags();
    testDays();
    testTop();
    testBlocks();
    testHosts();
    testHourly();
    testAB();
    testCenti();
    testMinerName();
    testAutoReboot();
    printf("hc_v2: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
