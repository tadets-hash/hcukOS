// hcukOS v2 final - item 19: worker + uptime stored with each daily best, old format migrates without loss
#include <cstdio>
#include <cstring>
#include <cstddef>
#include "hc_v2.h"
static int ok = 0, bad = 0;
#define CHECK(c) do { if (c) ok++; else { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int main()
{
    using namespace hc;
    printf("Hist2 %zu bytes, alpha format %zu bytes\n", sizeof(Hist2), offsetof(Hist2, dayWorker));
    CHECK(sizeof(Hist2) + sizeof(Hist2Hdr) <= 0x4000);
    CHECK(offsetof(Hist2, dayWorker) == 14776);
    Hist2 *h = new Hist2();
    h->reset();
    uint32_t t0 = 1765000000u; // Dec 2025+
    CHECK(h->dayRecord(1000, t0, 1, 1, 1, 3, 7200));
    CHECK(h->dayRecord(2000, t0 + 86400, 2, 1, 1, 5, 90061));
    CHECK(!h->dayRecord(1500, t0 + 86400 + 60, 2, 1, 1, 7, 10)); // lower: ignored, keeps worker 5
    int i1 = h->bestDaysIdx(t0 + 86400 + 120, 7);
    CHECK(i1 >= 0 && h->days[i1].diff == 2000);
    CHECK(h->dayWorker[i1] == 5);
    CHECK(h->dayUptimeS(i1) == 90060);
    int i0 = h->bestDaysIdx(t0 + 60, 1);
    CHECK(i0 >= 0 && h->dayWorker[i0] == 3 && h->dayUptimeS(i0) == 7200);
    // first minute -> stored as 1 minute (known)
    CHECK(h->dayRecord(3000, t0 + 2 * 86400, 0, 1, 1, 2, 20));
    int i2 = h->bestDaysIdx(t0 + 2 * 86400 + 60, 1);
    CHECK(i2 >= 0 && h->dayUptimeS(i2) == 60);
    // migration: simulate an old record without worker/uptime, recover from a stored share with same ts+diff
    h->daySetWho(i1, 0, 0);
    CHECK(h->dayWorker[i1] == 0 && h->dayUptimeS(i1) == 0);
    ShareRec recs[2] = {};
    recs[0].diff = 2000; recs[0].ts = t0 + 86400; recs[0].worker = 5; recs[0].uptime = 90061;
    recs[1].diff = 999; recs[1].ts = 1;
    CHECK(h->dayRecoverWho(recs, 2) == 1);
    CHECK(h->dayWorker[i1] == 5 && h->dayUptimeS(i1) == 90060);
    CHECK(h->dayRecoverWho(recs, 2) == 0); // nothing left to fill
    // reset clears the parallel arrays
    h->resetShares(false);
    bool clear = true;
    for (int i = 0; i < DAYS_N; i++) if (h->dayWorker[i] || h->dayUptimeS(i)) clear = false;
    CHECK(clear);
    delete h;
    printf("final19: %d ok, %d failed\n", ok, bad);
    return bad ? 1 : 0;
}
