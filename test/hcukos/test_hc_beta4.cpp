// hcukOS beta4 host tests: split-bar widths (every pool labelled), worker names of best shares
// g++ -std=c++17 -Imain/hashchaser test/hcukos/test_hc_beta4.cpp -o /tmp/t4 && /tmp/t4
#include <stdio.h>
#include <string.h>
#include "hc_core.h"

static int g_ok = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_ok++; else { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

// copy of the pure helper in main/displays/hc_screens.cpp (that file needs LVGL)
static int hcSplitWidths(const int *eff, int n, int total, int *out)
{
    if (n <= 0) return 0;
    if (n == 1) { out[0] = total; return 1; }
    int minW = n <= 3 ? 40 : (n == 4 ? 34 : 26);
    if (minW * n > total) minW = total / n;
    int rest = total - minW * n;
    long sum = 0;
    for (int i = 0; i < n; i++) sum += eff[i] > 0 ? eff[i] : 0;
    int used = 0;
    for (int i = 0; i < n; i++) {
        int e = eff[i] > 0 ? eff[i] : 0;
        int extra = sum > 0 ? (int) ((long) rest * e / sum) : rest / n;
        out[i] = minW + extra;
        used += out[i];
    }
    int big = 0;
    for (int i = 1; i < n; i++) if (eff[i] > eff[big]) big = i;
    out[big] += total - used;
    return n;
}

int main()
{
    using namespace hc;
    // ---- split widths: 6 pools, one redistributed (0 %), all get a labelled segment
    {
        int eff[6] = {450, 250, 150, 100, 0, 50}, w[6];
        hcSplitWidths(eff, 6, 298, w);
        int sum = 0;
        for (int i = 0; i < 6; i++) { CHECK(w[i] >= 26); sum += w[i]; }
        CHECK(sum == 298);
        CHECK(w[0] > w[1] && w[1] > w[2]);
        CHECK(w[4] == 26);
    }
    {
        int eff[6] = {0, 0, 0, 0, 0, 0}, w[6]; // all connecting
        hcSplitWidths(eff, 6, 298, w);
        int sum = 0;
        for (int i = 0; i < 6; i++) sum += w[i];
        CHECK(sum == 298);
        CHECK(w[5] >= 49);
    }
    {
        int eff[1] = {1000}, w[1];
        hcSplitWidths(eff, 1, 298, w);
        CHECK(w[0] == 298);
    }
    // ---- worker part: only after the last '.', never the address
    {
        char b[WORKER_LEN];
        workerPart("bc1q8hxxxxxxxxxxxxxxxxxxxxxxxxxxxpazz.wmu5", b, sizeof(b));
        CHECK(strcmp(b, "wmu5") == 0);
        workerPart("bc1qaddressonly", b, sizeof(b));
        CHECK(b[0] == 0);
        workerPart("a.b.rig-2", b, sizeof(b));
        CHECK(strcmp(b, "rig-2") == 0);
        workerPart("addr.", b, sizeof(b));
        CHECK(b[0] == 0);
        workerPart(nullptr, b, sizeof(b));
        CHECK(b[0] == 0);
        workerPart("x.0123456789012345678901234567890123456789", b, sizeof(b));
        CHECK(strlen(b) == WORKER_LEN - 1);
    }
    // ---- worker table + records
    {
        static BestStore st;
        st.reset();
        static WorkerTable wt;
        wt.reset();
        uint16_t pin[6] = {0};
        bool ch = false;
        uint16_t a = wt.intern("wmu5", st, pin, 6, &ch);
        CHECK(a == 1 && ch);
        ch = false;
        CHECK(wt.intern("wmu5", st, pin, 6, &ch) == 1 && !ch);
        CHECK(wt.intern("", st, pin, 6, &ch) == 0);
        uint16_t b = wt.intern("nerdqx", st, pin, 6, &ch);
        CHECK(b == 2);
        st.record(1e9, 1750000000u, 0, 0, a);
        st.record(5e8, 1750000100u, 1, 1, b);
        CHECK(strcmp(wt.get(st.allTime.worker), "wmu5") == 0);
        ShareRec r = st.bestWithin(1750000200u, 86400);
        CHECK(strcmp(wt.get(r.worker), "wmu5") == 0);
        CHECK(strcmp(wt.get(st.top[1].worker), "nerdqx") == 0);
        // fill the table: referenced (1,2) and pinned entries survive, others are reused
        char n[16];
        for (int i = 0; i < 40; i++) {
            snprintf(n, sizeof(n), "w%d", i);
            pin[0] = wt.intern(n, st, pin, 6, &ch);
            CHECK(pin[0] != 0);
        }
        CHECK(strcmp(wt.get(1), "wmu5") == 0);
        CHECK(strcmp(wt.get(2), "nerdqx") == 0);
        CHECK(strcmp(wt.get(pin[0]), "w39") == 0);
        CHECK(sizeof(WorkerTable) <= 520);
        // old (beta3) records: worker field was padding = 0 -> unknown
        ShareRec old{1.0, 1, 0, 0, 0};
        CHECK(wt.get(old.worker)[0] == 0);
        CHECK(sizeof(ShareRec) == 24 && sizeof(ShareRecV1) == 16); // beta5: + uptime (v1 records migrate)
    }
    printf("%d/%d checks passed\n", g_ok, g_ok + g_fail);
    return g_fail ? 1 : 0;
}
