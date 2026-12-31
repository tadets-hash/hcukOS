// hcukOS v2.1.0-rc7 host tests: fast job-switch burst coordinator, stale-epoch guard, latency & stale metrics
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "hashchaser/hc_jobswitch.h"

static void fillHash(uint8_t out[32], uint8_t tag) {
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(tag + i);
}

int main() {
    hc::JobSwitchTracker t;
    uint8_t hOld[32], hNew[32], hBtc[32];
    fillHash(hOld, 0x10);
    fillHash(hNew, 0x50);
    fillHash(hBtc, 0xA0);

    // 1. Initial notify on 5 DGB slots (0..4) and 1 BTC slot (5)
    for (int i = 0; i < 5; i++) {
        uint32_t sib = 0;
        uint32_t g = t.onNotify(i, hOld, true, 1000 + i * 100, &sib);
        assert(g == 2);
        assert(sib == 0);
        assert(t.onAsicPush(i, g, 3000 + i * 100));
    }
    {
        uint32_t sib = 0;
        uint32_t g = t.onNotify(5, hBtc, true, 1500, &sib);
        assert(g == 2);
        assert(sib == 0);
        assert(t.onAsicPush(5, g, 3500));
    }
    // Drain urgent mask
    while (t.popUrgent() >= 0) {}

    // 2. clean_jobs=false must NOT bump gen or mark urgent (never drops valid shares)
    {
        uint32_t gBefore = t.gen(0);
        uint32_t sib = 0;
        uint32_t gAfter = t.onNotify(0, hOld, false, 10000, &sib);
        assert(gAfter == gBefore);
        assert(sib == 0);
        assert(!t.hasUrgent());
        assert(t.isGenCurrent(0, gBefore));
    }

    // 3. New DGB block arrives on slot 0: siblings 1..4 invalidated, BTC slot 5 untouched!
    {
        uint32_t sib = 0;
        uint32_t g0 = t.onNotify(0, hNew, true, 20000, &sib);
        assert(g0 == 3);
        assert(sib == ((1u << 1) | (1u << 2) | (1u << 3) | (1u << 4)));
        assert(t.isStaleWaiting(1, 20500));
        assert(t.isStaleWaiting(4, 20500));
        assert(!t.isStaleWaiting(0, 20500));
        assert(!t.isStaleWaiting(5, 20500)); // BTC untouched!
        assert(t.isGenCurrent(5, 2));       // BTC gen unchanged!
        assert(!t.isGenCurrent(1, 2));      // DGB sibling gen bumped!
        assert(t.popUrgent() == 0);         // Slot 0 immediately popped as urgent
        assert(t.onAsicPush(0, g0, 22500)); // 2.5 ms latency
        auto m0 = t.metrics(0);
        assert(m0.switchCount == 2);
        assert(fabs(m0.lastMs - 2.5f) < 0.01f);
        assert(fabs(m0.maxMs - 2.5f) < 0.01f);
    }

    // 4. Sibling 1..4 notifies arrive in a burst; staleWait clears and burst drains fairly
    for (int i = 1; i <= 4; i++) {
        uint32_t sib = 0;
        uint32_t gi = t.onNotify(i, hNew, true, 21000 + i * 200, &sib);
        assert(sib == 0); // already invalidated
        assert(!t.isStaleWaiting(i, 21500));
        assert(t.isGenCurrent(i, gi));
    }
    int popped = 0;
    int seenMask = 0;
    while (true) {
        int u = t.popUrgent();
        if (u < 0) break;
        seenMask |= (1 << u);
        popped++;
    }
    assert(popped == 4);
    assert(seenMask == ((1 << 1) | (1 << 2) | (1 << 3) | (1 << 4)));

    // 5. Mid-sendWork race: clean_jobs arrives after build, before onAsicPush -> must return false!
    {
        uint32_t builtGen = t.gen(0);
        uint32_t sib = 0;
        uint32_t newerGen = t.onNotify(0, hOld, true, 50000, &sib);
        assert(newerGen == builtGen + 1);
        assert(!t.onAsicPush(0, builtGen, 51000)); // stale job rejected!
        assert(t.onAsicPush(0, newerGen, 52000));  // new job accepted!
    }

    // 6. Safety timeout on staleWait (2 s)
    {
        uint32_t sib = 0;
        t.onNotify(1, hNew, true, 60000, &sib);
        // slot 0 had hOld, now slot 1 has hNew -> check timeout on a stale-waiting slot
        t.onNotify(2, hOld, true, 61000, &sib);
        t.onNotify(3, hOld, true, 61000, &sib);
        t.onNotify(2, hNew, true, 62000, &sib);
        assert(t.isStaleWaiting(3, 62500));
        assert(!t.isStaleWaiting(3, 62000 + hc::JobSwitchTracker::STALE_WAIT_TIMEOUT_US + 1));
    }

    // 7. Stale reason detection (SV1 + SV2)
    assert(hc::JobSwitchTracker::isStaleReason(21, "Job not found"));
    assert(hc::JobSwitchTracker::isStaleReason(21, nullptr));
    assert(hc::JobSwitchTracker::isStaleReason(0, "stale-previous-block"));
    assert(hc::JobSwitchTracker::isStaleReason(0, "stale-share"));
    assert(hc::JobSwitchTracker::isStaleReason(0, "Job Not Found (= stale)"));
    assert(!hc::JobSwitchTracker::isStaleReason(23, "low difficulty share"));
    assert(!hc::JobSwitchTracker::isStaleReason(22, "duplicate share"));
    assert(!hc::JobSwitchTracker::isStaleReason(0, ""));

    // 8. Stale % and resetStats
    t.onStaleRejected(0);
    t.onStaleRejected(0);
    assert(t.metrics(0).stale == 2);
    assert(fabs(hc::JobSwitchTracker::stalePct(98, 2, 2) - 2.0) < 0.001);
    assert(fabs(hc::JobSwitchTracker::stalePct(0, 0, 0) - 0.0) < 0.001);
    t.resetStats(0);
    assert(t.metrics(0).stale == 0);
    assert(t.metrics(0).switchCount == 0);

    printf("test_hc_rc7: ALL PASSED\n");
    return 0;
}
