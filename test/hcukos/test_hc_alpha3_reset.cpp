// hcukOS v2.0.0-alpha.3 host tests: "Reset best shares" = Top Shares + session best ONLY;
// the separate danger button wipes period cards + daily history (all-time best and Blocks Found survive both)
#include <stdio.h>
#include <string.h>
#include <new>
#include "hc_v2.h"
#include "hc_price.h"

using namespace hc;
static int g_ok = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_ok++; else { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

struct World {
    BestStore *b; Hist2 *h; BestPair pair; uint32_t now;
    World() { b = new BestStore; h = new Hist2; b->reset(); h->reset(); now = 1796800000u; }
    ~World() { delete b; delete h; }
    void share(double d, uint32_t ts)
    {
        b->record(d, ts, 0, 0);
        ShareRec r{}; r.diff = d; r.ts = ts;
        h->topRecord(r); h->dayRecord(d, ts, 0, 1, 0);
        pair.onShare(d);
    }
    // the same steps the firmware takes (hc_service.cpp bestResetTop / bestReset(false))
    void resetTop() { h->resetTop(); b->resetTop(); pair.resetSession(); }
    void wipeHistory() { h->resetShares(true); b->resetKeepAllTime(true); pair.resetSession(); }
};

int main()
{
    for (int mode = 0; mode < 2; mode++) {
        World w;
        // a year of shares, one per 5 days, rising; a record 3 h ago; recent smaller ones
        for (int i = 0; i < 70; i++) w.share(1e5 * (i + 1), w.now - (uint32_t) (360 - i * 5) * 86400u);
        w.share(49.1e6, w.now - 3 * 3600);
        w.share(2e6, w.now - 600);
        BlockRec blk{}; blk.diff = 49.1e6; blk.netDiff = 4.2e7; blk.ts = w.now - 3 * 3600; blk.height = 123456;
        w.h->blockAdd(blk);

        // snapshot of everything the period cards read
        double d24 = w.b->bestWithin(w.now, 86400).diff, d7 = w.h->bestDays(w.now, 7).diff, d30 = w.h->bestDays(w.now, 30).diff;
        double d330 = w.h->bestDays(w.now, 330).diff, d365 = w.h->bestDays(w.now, 365).diff, all = w.b->allTime.diff;
        int topN = w.h->topCount();
        CHECK(d24 == 49.1e6 && d330 > 0 && d365 > 0 && all == 49.1e6 && topN > 50);
        int daysUsed = 0; for (int i = 0; i < DAYS_N; i++) daysUsed += w.h->days[i].ts != 0;
        CHECK(daysUsed > 50);
        CHECK(w.pair.session == 49100000u);

        if (mode == 0) {
            // ---- "Reset best shares": Top Shares + session best only
            w.resetTop();
            CHECK(w.h->topCount() == 0);
            CHECK(w.b->top[0].diff == 0);                       // stock top-10 table too
            CHECK(w.pair.session == 0);
            CHECK(w.pair.allTime == 49100000u);
            // period cards untouched
            CHECK(w.b->bestWithin(w.now, 86400).diff == d24);
            CHECK(w.h->bestDays(w.now, 7).diff == d7 && w.h->bestDays(w.now, 30).diff == d30);
            CHECK(w.h->bestDays(w.now, 330).diff == d330 && w.h->bestDays(w.now, 365).diff == d365);
            int du = 0; for (int i = 0; i < DAYS_N; i++) du += w.h->days[i].ts != 0;
            CHECK(du == daysUsed);                               // daily history intact
            CHECK(w.b->allTime.diff == all);
            // Blocks Found intact
            CHECK(w.h->blockCount() == 1 && w.h->blockTotal == 1 && w.h->blockAt(0).height == 123456);
            // the table fills again from new shares
            w.share(3e6, w.now + 60);
            CHECK(w.h->topCount() == 1 && w.pair.session == 3000000u);
            // hourly / daily / weekly rings still there
            int hr = 0; for (int i = 0; i < BEST_HOURS; i++) hr += w.b->hourly[i].diff > 0;
            CHECK(hr > 0);
        } else {
            // ---- danger button: period cards + daily history + top wiped; all-time + blocks stay
            w.wipeHistory();
            CHECK(w.h->topCount() <= 1);                         // only the all-time entry may remain
            int du = 0; for (int i = 0; i < DAYS_N; i++) du += w.h->days[i].ts != 0;
            CHECK(du == 0);
            CHECK(w.h->bestDays(w.now, 365).diff == 0);
            CHECK(w.b->bestWithin(w.now, 86400).diff == 0);
            CHECK(w.b->allTime.diff == all);
            CHECK(w.pair.session == 0);
            CHECK(w.h->blockCount() == 1 && w.h->blockAt(0).height == 123456);
        }
    }
    printf("alpha3-reset: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
