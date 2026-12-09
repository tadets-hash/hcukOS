// hcukOS v2.0.0-alpha.3 host tests: a real block must reach the OUTBOUND notifier (webhook) from any connection
// (P1-P6, primary or backup), with retries, never displaced by lesser messages, and never silently skipped.
#include <stdio.h>
#include <string.h>
#include <vector>
#include <string>
#include "hc_core.h"
#include "hc_alerthook.h"

static int g_ok = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_ok++; else { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace hc;

// ---- model of the firmware chain: bestRecord -> AlertDecider -> alert ring -> alertService -> HookQueue -> hookTask
struct FakeNet {                 // the transport behind esp_http_client
    int failFirst = 0;           // first N sends fail (transport error)
    int httpStatus = 200;
    std::vector<std::string> delivered;
    int calls = 0;
    bool send(const char *text, int *st) { calls++; if (calls <= failFirst) { *st = 0; return false; } *st = httpStatus; if (hookDelivered(true, httpStatus)) { delivered.push_back(text); return true; } return false; }
};
struct Pipe {
    AlertDecider dec; HookCfg cfg; HookQueue<6> q; FakeNet net; uint32_t now = 1000;
    std::vector<std::string> skipped;
    // alertCheckNamed + alertService for one share on connection `ch` (coin = ticker the connection reports)
    int share(int ch, bool backup, const char *coin, double diff, double netDiff, double prevAll)
    {
        int type = dec.decide(diff, netDiff, prevAll, prevAll, true, now, true, BEST_ALERT_ALLTIME_24H);
        if (type == ALERT_NONE) return type;
        HookGate g = hookGate(cfg, type);
        if (g != HG_SEND) { skipped.push_back(hookGateText(g, type)); return type; }
        char t[320];
        char pool[24]; snprintf(pool, sizeof pool, "P%d%s", ch + 1, backup ? " backup" : "");
        formatHookText(t, sizeof t, type, "Tabit", coin, "49.1M", "48.0M", pool, "tabit", "3h 2m", "v-test");
        q.push(t, type, now);
        return type;
    }
    // hookTask loop until the queue is empty (advancing the clock)
    void run()
    {
        for (int guard = 0; guard < 5000; guard++) {
            HookJob j;
            if (!q.popDue(now, j)) { if (q.size() == 0) return; now++; continue; }
            int st = 0;
            if (net.send(j.text, &st)) continue;
            if (!hookRetryable(st != 0, st)) continue;
            q.retry(j, now);
        }
    }
};

int main()
{
    // ---- 1. a real block on every connection, primary and backup, reaches the notifier
    for (int backup = 0; backup < 2; backup++)
        for (int ch = 0; ch < 6; ch++) {
            Pipe p; p.cfg.hook = true; p.cfg.urlSet = true;
            int type = p.share(ch, backup, "AUR", 49.1e6, 49.0e6, 20e6);
            CHECK(type == ALERT_POSSIBLE_BLOCK);
            p.run();
            CHECK(p.net.delivered.size() == 1);
            if (p.net.delivered.size() == 1) {
                char want[16]; snprintf(want, sizeof want, "P%d", ch + 1);
                CHECK(p.net.delivered[0].find("POSSIBLE BLOCK!") == 0);
                CHECK(p.net.delivered[0].find(want) != std::string::npos);
                CHECK(p.net.delivered[0].find("AUR") != std::string::npos);          // the live coin, not DGB
                CHECK(backup == (p.net.delivered[0].find("backup") != std::string::npos));
            }
        }

    // ---- 2. the Simulate-block share (1.01 x a fake network difficulty) takes the same road
    {
        Pipe p; p.cfg.hook = true; p.cfg.urlSet = true;
        double net = 1e6;
        CHECK(p.share(5, false, "AUR", net * 1.01, net, net * 100) == ALERT_POSSIBLE_BLOCK);
        p.run();
        CHECK(p.net.delivered.size() == 1 && p.net.delivered[0].find("POSSIBLE BLOCK!") == 0);
    }

    // ---- 3. transient failures are retried until the notifier answers; the block is not lost
    {
        Pipe p; p.cfg.hook = true; p.cfg.urlSet = true; p.net.failFirst = 3;   // TLS / DNS hiccups
        p.share(5, false, "AUR", 49.1e6, 49.0e6, 20e6);
        p.run();
        CHECK(p.net.calls == 4 && p.net.delivered.size() == 1);
        // HTTP 500 / 429 are retried, HTTP 400 is not
        Pipe a; a.cfg.hook = true; a.cfg.urlSet = true; a.net.httpStatus = 500;
        a.share(0, false, "AUR", 49.1e6, 49.0e6, 20e6); a.run();
        CHECK(a.net.calls == hookMaxAttempts(ALERT_POSSIBLE_BLOCK) && a.net.delivered.empty());
        Pipe b; b.cfg.hook = true; b.cfg.urlSet = true; b.net.httpStatus = 400;
        b.share(0, false, "AUR", 49.1e6, 49.0e6, 20e6); b.run();
        CHECK(b.net.calls == 1);
    }

    // ---- 4. nothing is skipped silently: every gate has a reason
    {
        Pipe p; p.cfg.hook = false; p.cfg.urlSet = true;
        p.share(2, false, "AUR", 49.1e6, 49.0e6, 20e6);
        CHECK(p.skipped.size() == 1 && strstr(p.skipped[0].c_str(), "Webhook switch is off"));
        Pipe q2; q2.cfg.hook = true; q2.cfg.urlSet = true; q2.cfg.hookBlock = false;
        q2.share(2, false, "AUR", 49.1e6, 49.0e6, 20e6);
        CHECK(q2.skipped.size() == 1 && strstr(q2.skipped[0].c_str(), "POSSIBLE BLOCK!\" is unticked"));
        Pipe q3; q3.cfg.hook = true; q3.cfg.urlSet = false;
        q3.share(2, false, "AUR", 49.1e6, 49.0e6, 20e6);
        CHECK(q3.skipped.size() == 1 && strstr(q3.skipped[0].c_str(), "no webhook URL"));
        // the Test alert ignores the per-type ticks (that is why it worked while a block did not)
        HookCfg c; c.hook = true; c.urlSet = true; c.hookBlock = false; c.hookBest = false;
        CHECK(hookGate(c, ALERT_TEST) == HG_SEND && hookGate(c, ALERT_POSSIBLE_BLOCK) == HG_OFF_TYPE);
    }

    // ---- 5. a block is never displaced by "new best" chatter, even with a full queue
    {
        HookQueue<6> q; uint32_t now = 10;
        for (int i = 0; i < 6; i++) CHECK(q.push("new best", ALERT_BEST_ALL, now + i));
        CHECK(q.push("another best", ALERT_BEST_24H, now));               // full of bests: the oldest best is replaced
        CHECK(q.push("BLOCK", ALERT_POSSIBLE_BLOCK, now));                // block displaces the oldest best
        HookJob j; CHECK(q.popDue(now + 100, j) && j.type == ALERT_POSSIBLE_BLOCK);   // and goes out first
        for (int i = 0; i < 6; i++) q.push("BLOCK", ALERT_POSSIBLE_BLOCK, now);
        CHECK(!q.push("late best", ALERT_BEST_ALL, now));                 // best cannot displace blocks
        CHECK(q.push("BLOCK2", ALERT_POSSIBLE_BLOCK, now));               // block still gets in (oldest block replaced)
    }

    // ---- 6. text: long names/workers stay inside the message buffer and keep the coin
    {
        char t[320];
        formatHookText(t, sizeof t, ALERT_POSSIBLE_BLOCK, "Tabit", "AUR", "49.1M", "48.0M", "FenixPool solo AUR", "wallet.tabit", "1h", "v");
        CHECK(strstr(t, "AUR share 49.1M >= network 48.0M on FenixPool solo AUR") != nullptr);
        CHECK(strlen(t) < sizeof t - 1);
    }

    printf("alpha3-alert: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
