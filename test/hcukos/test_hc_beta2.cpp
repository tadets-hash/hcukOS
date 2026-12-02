// hcukOS beta2 host unit tests: percentage normalisation, offline redistribution,
// weighted dispatch and failover / recovery timing (main/hashchaser/hc_core.h)
// build: g++ -std=c++17 -Wall -I../../main/hashchaser test_hc_beta2.cpp -o t2 && ./t2
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <string>
#include "hc_core.h"

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static int sum(const int *a, int n) { int s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
static const int64_t S = 1000000LL;   // 1 s in us
static const int64_t MIN = 60 * S;

int main()
{
    using namespace hc;
    const int N = NUM_POOLS;

    // ------------------------------------------------ percentage normalisation
    {
        int in[N] = {50, 30, 20, 0, 0, 0}; bool on[N] = {1, 1, 1, 0, 0, 0}; int out[N];
        CHECK(normalizePercents(in, on, N, out) == 3);
        CHECK(out[0] == 50 && out[1] == 30 && out[2] == 20 && sum(out, N) == 100);
    }
    {   // does not sum to 100 -> scaled, exactly 100 (largest remainder)
        int in[N] = {1, 1, 1, 0, 0, 0}; bool on[N] = {1, 1, 1, 0, 0, 0}; int out[N];
        normalizePercents(in, on, N, out);
        CHECK(sum(out, N) == 100 && out[0] == 34 && out[1] == 33 && out[2] == 33);
    }
    {   // over 100
        int in[N] = {80, 60, 0, 0, 0, 60}; bool on[N] = {1, 1, 0, 0, 0, 1}; int out[N];
        normalizePercents(in, on, N, out);
        CHECK(sum(out, N) == 100 && out[0] == 40 && out[1] == 30 && out[5] == 30);
    }
    {   // disabled pools get nothing even with a value; negative counts as 0
        int in[N] = {50, 50, 40, -5, 0, 0}; bool on[N] = {1, 0, 1, 1, 0, 0}; int out[N];
        normalizePercents(in, on, N, out);
        CHECK(out[1] == 0 && out[3] == 0 && sum(out, N) == 100);
        CHECK(out[0] == 56 && out[2] == 44);
    }
    {   // all enabled at 0 -> equal split
        int in[N] = {0, 0, 0, 0, 0, 0}; bool on[N] = {1, 1, 1, 1, 1, 1}; int out[N];
        CHECK(normalizePercents(in, on, N, out) == 6);
        CHECK(sum(out, N) == 100);
        for (int i = 0; i < N; i++) CHECK(out[i] == 16 || out[i] == 17);
    }
    {   // nothing enabled
        int in[N] = {100, 0, 0, 0, 0, 0}; bool on[N] = {0, 0, 0, 0, 0, 0}; int out[N];
        CHECK(normalizePercents(in, on, N, out) == 0 && sum(out, N) == 0);
    }
    {   // single pool -> 100
        int in[N] = {0, 0, 7, 0, 0, 0}; bool on[N] = {0, 0, 1, 0, 0, 0}; int out[N];
        normalizePercents(in, on, N, out);
        CHECK(out[2] == 100 && sum(out, N) == 100);
    }

    // ------------------------------------------------ redistribution
    {   // preset 50/30/20 (permille), pool 2 offline -> 50:20 proportional = 714/286
        int pre[N] = {500, 300, 200, 0, 0, 0}; bool live[N] = {1, 0, 1, 0, 0, 0}; int eff[N];
        CHECK(redistribute(pre, live, N, eff) == 2);
        CHECK(eff[1] == 0 && sum(eff, N) == 1000);
        CHECK(eff[0] == 714 && eff[2] == 286);
    }
    {   // everything live -> preset unchanged
        int pre[N] = {400, 300, 200, 100, 0, 0}; bool live[N] = {1, 1, 1, 1, 1, 1}; int eff[N];
        redistribute(pre, live, N, eff);
        CHECK(eff[0] == 400 && eff[1] == 300 && eff[2] == 200 && eff[3] == 100 && eff[4] == 0);
    }
    {   // only one live pool gets everything
        int pre[N] = {500, 300, 200, 0, 0, 0}; bool live[N] = {0, 0, 1, 0, 0, 0}; int eff[N];
        CHECK(redistribute(pre, live, N, eff) == 1 && eff[2] == 1000);
    }
    {   // nobody live
        int pre[N] = {500, 500, 0, 0, 0, 0}; bool live[N] = {0, 0, 0, 0, 0, 0}; int eff[N];
        CHECK(redistribute(pre, live, N, eff) == 0 && sum(eff, N) == 0);
    }
    {   // a live pool with 0 preset does not receive a share
        int pre[N] = {600, 400, 0, 0, 0, 0}; bool live[N] = {0, 1, 1, 0, 0, 0}; int eff[N];
        redistribute(pre, live, N, eff);
        CHECK(eff[1] == 1000 && eff[2] == 0);
    }
    {   // recovery: restoring the pool restores the preset exactly
        int pre[N] = {170, 170, 170, 170, 160, 160}; bool live[N] = {1, 1, 1, 1, 1, 1}; int eff[N];
        live[3] = false; redistribute(pre, live, N, eff);
        CHECK(eff[3] == 0 && sum(eff, N) == 1000);
        live[3] = true; redistribute(pre, live, N, eff);
        for (int i = 0; i < N; i++) CHECK(eff[i] == pre[i]);
    }

    // ------------------------------------------------ weighted dispatch
    {
        int w[N] = {500, 300, 200, 0, 0, 0}; int cnt[N] = {0};
        WeightedPicker p;
        for (int i = 0; i < 10000; i++) cnt[p.pick(w, N)]++;
        CHECK(cnt[0] == 5000 && cnt[1] == 3000 && cnt[2] == 2000 && cnt[3] == 0);
        // smoothness: in any window of 10 picks pool 1 gets 5
        WeightedPicker q; int c0 = 0;
        for (int i = 0; i < 10; i++) c0 += q.pick(w, N) == 0;
        CHECK(c0 == 5);
        int z[N] = {0}; CHECK(p.pick(z, N) == -1);
        int one[N] = {0, 0, 0, 0, 0, 1000}; CHECK(p.pick(one, N) == 5);
    }
    {   // dispatch follows redistribution immediately
        int pre[N] = {500, 300, 200, 0, 0, 0}; bool live[N] = {1, 0, 1, 0, 0, 0}; int eff[N], cnt[N] = {0};
        redistribute(pre, live, N, eff);
        WeightedPicker p;
        for (int i = 0; i < 1000; i++) cnt[p.pick(eff, N)]++;
        CHECK(cnt[1] == 0 && std::abs(cnt[0] - 714) <= 1 && std::abs(cnt[2] - 286) <= 1);
    }

    // ------------------------------------------------ failover / offline / recovery timing
    const int64_t FAIL = 90 * S, RECHECK = 15 * MIN;
    int target = -1;
    {   // pool with a dedicated backup: primary -> backup after 90 s without work
        ChannelFsm f; f.reset(2, 0);
        CHECK(f.step(10 * S, true, true, FAIL, RECHECK, target) == ChannelFsm::NONE);
        CHECK(f.step(60 * S, false, true, FAIL, RECHECK, target) == ChannelFsm::NONE);   // 50 s down
        CHECK(f.step(100 * S, false, true, FAIL, RECHECK, target) == ChannelFsm::NONE);  // 90 s down (not > 90)
        CHECK(f.step(101 * S, false, true, FAIL, RECHECK, target) == ChannelFsm::SWITCH && target == 1);
        f.switchTo(1, 101 * S);
        // on backup and healthy: no primary probe before the recheck interval
        CHECK(f.step(101 * S + 14 * MIN, true, true, FAIL, RECHECK, target) == ChannelFsm::NONE);
        CHECK(f.step(101 * S + 15 * MIN, true, true, FAIL, RECHECK, target) == ChannelFsm::PROBE_PRIMARY);
        // probe failed -> next probe another 15 min later
        CHECK(f.step(101 * S + 20 * MIN, true, true, FAIL, RECHECK, target) == ChannelFsm::NONE);
        CHECK(f.step(101 * S + 30 * MIN, true, true, FAIL, RECHECK, target) == ChannelFsm::PROBE_PRIMARY);
        // primary reachable -> back to primary
        f.switchTo(0, 101 * S + 30 * MIN);
        CHECK(f.candIdx == 0 && !f.offline);
    }
    {   // backup also down and other pools live -> offline (redistributed), recheck every 15 min
        ChannelFsm f; f.reset(2, 0);
        f.step(5 * S, true, true, FAIL, RECHECK, target);
        CHECK(f.step(96 * S, false, true, FAIL, RECHECK, target) == ChannelFsm::SWITCH && target == 1);
        f.switchTo(1, 96 * S);
        CHECK(f.step(186 * S, false, true, FAIL, RECHECK, target) == ChannelFsm::NONE);
        CHECK(f.step(187 * S, false, true, FAIL, RECHECK, target) == ChannelFsm::GO_OFFLINE);
        f.goOffline(187 * S);
        CHECK(f.offline);
        CHECK(f.step(187 * S + 14 * MIN, false, true, FAIL, RECHECK, target) == ChannelFsm::NONE);
        CHECK(f.step(187 * S + 15 * MIN, false, true, FAIL, RECHECK, target) == ChannelFsm::PROBE_ALL);
        CHECK(f.step(187 * S + 16 * MIN, false, true, FAIL, RECHECK, target) == ChannelFsm::NONE);
        CHECK(f.step(187 * S + 30 * MIN, false, true, FAIL, RECHECK, target) == ChannelFsm::PROBE_ALL);
        // probe found the pool reachable -> restore preset share
        f.switchTo(0, 187 * S + 30 * MIN);
        CHECK(!f.offline && f.candIdx == 0);
        // a fresh 90 s grace after waking up
        CHECK(f.step(187 * S + 30 * MIN + 80 * S, false, true, FAIL, RECHECK, target) == ChannelFsm::NONE);
    }
    {   // no backup: straight to offline once the grace period is over
        ChannelFsm f; f.reset(1, 0);
        CHECK(f.step(91 * S, false, true, FAIL, RECHECK, target) == ChannelFsm::GO_OFFLINE);
    }
    {   // configurable recheck interval (5 min)
        ChannelFsm f; f.reset(1, 0);
        f.goOffline(0);
        CHECK(f.step(4 * MIN, false, true, FAIL, 5 * MIN, target) == ChannelFsm::NONE);
        CHECK(f.step(5 * MIN, false, true, FAIL, 5 * MIN, target) == ChannelFsm::PROBE_ALL);
    }
    {   // offline but nobody else is live any more -> wake up immediately (never stop mining)
        ChannelFsm f; f.reset(2, 0);
        f.goOffline(10 * S);
        CHECK(f.step(20 * S, false, false, FAIL, RECHECK, target) == ChannelFsm::SWITCH && target == 0);
    }
    {   // last pool standing never goes offline: cycles its candidates instead
        ChannelFsm f; f.reset(2, 0);
        CHECK(f.step(91 * S, false, false, FAIL, RECHECK, target) == ChannelFsm::SWITCH && target == 1);
        f.switchTo(1, 91 * S);
        CHECK(f.step(182 * S, false, false, FAIL, RECHECK, target) == ChannelFsm::SWITCH && target == 0);
        ChannelFsm g; g.reset(1, 0);
        CHECK(g.step(91 * S, false, false, FAIL, RECHECK, target) == ChannelFsm::NONE);
        CHECK(g.step(150 * S, false, false, FAIL, RECHECK, target) == ChannelFsm::NONE); // timer re-armed
    }
    {   // idle connection
        ChannelFsm f; f.reset(0, 0);
        CHECK(f.step(1000 * S, false, true, FAIL, RECHECK, target) == ChannelFsm::NONE);
    }
    // recheck clamp
    CHECK(clampRecheckMin(0) == 15 && clampRecheckMin(-3) == 15 && clampRecheckMin(1) == 1 && clampRecheckMin(999) == 240);
    CHECK(std::string(poolStatusName(ST_REDISTRIBUTED)) == "redistributed" && std::string(poolStatusName(ST_ON_BACKUP)) == "on_backup");

    // --- boot-loop guard (beta1 field report)
    CHECK(bootGuardNext(0) == 1 && bootGuardNext(2) == 3 && bootGuardNext(250) == 250 && bootGuardNext(255) == 250);
    CHECK(!bootGuardTrip(1) && !bootGuardTrip(2) && bootGuardTrip(3) && bootGuardTrip(9));
    {   // three early resets in a row trip; a healthy run in between resets the count
        uint8_t cnt = 0; int trips = 0;
        for (int boot = 0; boot < 3; boot++) { cnt = bootGuardNext(cnt); if (bootGuardTrip(cnt)) { trips++; cnt = 0; } }
        CHECK(trips == 1 && cnt == 0);
        cnt = 0; trips = 0;
        for (int boot = 0; boot < 6; boot++) {
            cnt = bootGuardNext(cnt); if (bootGuardTrip(cnt)) { trips++; cnt = 0; }
            if (boot % 2 == 1) cnt = 0; // every second boot ran healthily for 60 s
        }
        CHECK(trips == 0);
    }
    {   // health gate: needs 60 s uptime AND a free manager lock, fires once
        HealthGate g;
        CHECK(!g.step(59LL * 1000000, true));
        CHECK(!g.step(61LL * 1000000, false));
        CHECK(g.step(62LL * 1000000, true));
        CHECK(!g.step(70LL * 1000000, true));
    }
    {   // lock watch: short holds are fine, 120 s stuck = deadlock
        LockWatch w; w.init(0);
        int64_t s = 1000000;
        CHECK(!w.step(2 * s, false));
        CHECK(!w.step(4 * s, true));           // got it again
        CHECK(!w.step(100 * s, false));        // 96 s stuck
        CHECK(w.freeWithin(12 * s, 10 * s) && !w.freeWithin(20 * s, 10 * s));
        CHECK(!w.step(123 * s, false));        // 119 s
        CHECK(w.step(124 * s, false));         // 120 s -> deadlock
        CHECK(!w.step(125 * s, true));         // recovers
    }
    CHECK(strcmp(safeReasonName(SAFE_DEADLOCK), "deadlock") == 0 && safeReasonName(SAFE_NONE)[0] == 0);

    printf("%d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
