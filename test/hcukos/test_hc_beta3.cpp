// hcukOS beta3 host tests: percentage-only profiles (old locked/overflow profiles migrate),
// start-up / liveness watchdog, display-init crash policy, health gate.
// build: g++ -std=c++17 -I../../main/hashchaser -I../../components/arduinojson test_hc_beta3.cpp -o t3 && ./t3
#include <cstdio>
#include <cstring>
#include "hc_core.h"
#include "hc_profile.h"

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace hc;

static PoolProfile parse(const char *json, bool *ok = nullptr)
{
    JsonDocument d;
    deserializeJson(d, json);
    PoolProfile p;
    bool r = parseProfile(d.as<JsonVariantConst>(), p);
    if (ok) *ok = r;
    return p;
}

int main()
{
    const int64_t S = 1000000;
    {   // beta1 locked + overflow profile (no percentages): becomes pool 1 = 100 %
        PoolProfile p = parse("{\"mode\":1,\"lockGh\":3400,\"primary\":1,\"overflow\":3,\"primaryBackups\":[2],\"overflowBackups\":[4]}");
        CHECK(p.pct[0] == 100 && p.onMask == 0x01);
        for (int i = 1; i < NUM_POOLS; i++) CHECK(p.pct[i] == 0);
    }
    {   // beta2 overflow ON profile that also carried percentages: percentages win, mode ignored
        PoolProfile p = parse("{\"mode\":1,\"overflowOn\":true,\"lockGh\":0,\"percent\":[60,40,0,0,0,0],\"poolOn\":[true,true,false,false,false,false]}");
        CHECK(p.pct[0] == 60 && p.pct[1] == 40 && p.onMask == 0x03);
    }
    {   // percentages normalised over enabled pools, disabled pool keeps 0
        PoolProfile p = parse("{\"percent\":[50,50,50,0,0,0],\"poolOn\":[true,false,true,false,false,false]}");
        CHECK(p.pct[0] == 50 && p.pct[1] == 0 && p.pct[2] == 50 && p.onMask == 0x05);
        p = parse("{\"percent\":[1,1,1,0,0,0],\"poolOn\":[true,true,true,false,false,false]}");
        CHECK(p.pct[0] + p.pct[1] + p.pct[2] == 100 && p.onMask == 0x07);
    }
    {   // nothing enabled / enabled with 0 %: pool 1 only
        PoolProfile p = parse("{\"percent\":[0,0,0,0,0,0],\"poolOn\":[false,false,false,false,false,false]}");
        CHECK(p.pct[0] == 100 && p.onMask == 0x01);
        p = parse("{\"percent\":[0,30,0,0,0,0],\"poolOn\":[true,true,false,false,false,false]}");
        CHECK(p.pct[1] == 100 && p.onMask == 0x02); // pool 1 on at 0 % is not used
    }
    {   // 6 pools
        PoolProfile p = parse("{\"percent\":[10,10,20,20,20,20],\"poolOn\":[true,true,true,true,true,true]}");
        int sum = 0; for (int i = 0; i < NUM_POOLS; i++) sum += p.pct[i];
        CHECK(sum == 100 && p.onMask == 0x3f && p.pct[5] == 20);
    }
    {   // not an object
        bool ok = true; parse("[1,2]", &ok); CHECK(!ok);
    }
    {   // JSON out: only percent + poolOn (no mode / lock / overflow keys)
        PoolProfile p = parse("{\"percent\":[70,30,0,0,0,0]}");
        JsonDocument d; profileToJson(p, d.to<JsonObject>());
        CHECK(d["percent"][0] == 70 && d["percent"][1] == 30 && d["poolOn"][1] == true && d["poolOn"][2] == false);
        CHECK(!d["mode"].is<int>() && d["lockGh"].isNull() && d["overflowOn"].isNull() && d["primary"].isNull());
        // round trip
        char buf[256]; serializeJson(d, buf, sizeof(buf));
        PoolProfile q = parse(buf);
        CHECK(memcmp(q.pct, p.pct, sizeof(p.pct)) == 0 && q.onMask == p.onMask);
    }
    {   // start-up watchdog: web server must be up within 90 s
        BootWatch w;
        CHECK(w.step(89 * S, false, 0, false, 0) == BootWatch::NONE);
        CHECK(w.step(90 * S, false, 0, false, 0) == BootWatch::RESTART_NO_WEB);
        BootWatch w2;
        CHECK(w2.step(500 * S, true, 0, false, 0) == BootWatch::NONE); // web up, no system task yet
    }
    {   // system task stall (300 s), shutdown = heartbeat 0 = not watched
        BootWatch w;
        CHECK(w.step(400 * S, true, 101 * S, false, 0) == BootWatch::NONE);
        CHECK(w.step(401 * S, true, 101 * S, false, 0) == BootWatch::RESTART_SYS_STALL);
        CHECK(w.step(10000 * S, true, 0, false, 0) == BootWatch::NONE);
    }
    {   // LVGL stall: display fault reported once, never a restart
        BootWatch w;
        CHECK(w.step(100 * S, true, 99 * S, true, 41 * S) == BootWatch::NONE);
        CHECK(w.step(101 * S, true, 100 * S, true, 41 * S) == BootWatch::DISPLAY_FAULT);
        CHECK(w.step(200 * S, true, 199 * S, true, 41 * S) == BootWatch::NONE);
        BootWatch w2; // display never came up: LVGL heartbeat not watched
        CHECK(w2.step(1000 * S, true, 999 * S, false, 0) == BootWatch::NONE);
    }
    {   // health gate needs the web server
        HealthGate g;
        CHECK(!g.step(61 * S, true, false));
        CHECK(g.step(62 * S, true, true));
        CHECK(!g.step(63 * S, true, true));
    }
    {   // display init crash policy: simulate a display that always crashes the init
        // (dinit left at 1 -> crashes++ at the next boot; a skipped boot also increments)
        uint8_t crashes = 0;
        int tried = 0, skipped = 0;
        bool dinit = false;
        for (int boot = 0; boot < 12; boot++) {
            if (dinit) crashes++;
            dinit = false;
            if (displaySkip(crashes)) { skipped++; crashes++; continue; } // boots without LCD (runs fine)
            tried++;
            dinit = true; // init crashes
        }
        CHECK(skipped > 0 && tried > 0 && skipped >= tried); // most boots run without the LCD
        CHECK(!displaySkip(0) && !displaySkip(1) && displaySkip(2) && !displaySkip(3) && displaySkip(4));
    }
    CHECK(strcmp(safeReasonName(SAFE_HANG), "hang") == 0);

    printf("%d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
