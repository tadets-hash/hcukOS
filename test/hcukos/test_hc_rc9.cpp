// rc9: Block-Found Auto Pool Switch decision logic
#include "hc_bfswitch.h"
#include <assert.h>
#include <stdio.h>
using namespace hc::bf;
int main()
{
    ExplorerBlock b;
    // confirmed with 1 confirmation
    b.reached = true; b.found = true; b.inBest = true; b.height = 100; b.tip = 100;
    assert(confirmations(b) == 1);
    assert(decide(b, 1, 60, 1800, 86400) == V_CONFIRMED);
    // needs 3, only 1: wait
    assert(decide(b, 3, 60, 1800, 86400) == V_WAIT);
    b.tip = 102;
    assert(decide(b, 3, 600, 1800, 86400) == V_CONFIRMED);
    // orphaned: found but not in best chain, after grace
    ExplorerBlock o; o.reached = true; o.found = true; o.inBest = false; o.height = 100; o.tip = 105;
    assert(decide(o, 1, 60, 1800, 86400) == V_WAIT);
    assert(decide(o, 1, 1900, 1800, 86400) == V_ORPHANED);
    // not found, height taken by another block
    ExplorerBlock m; m.reached = true; m.found = false; m.heightTaken = true; m.tip = 105;
    assert(decide(m, 1, 1900, 1800, 86400) == V_ORPHANED);
    assert(decide(m, 1, 60, 1800, 86400) == V_WAIT);
    // explorer unreachable: never switch, give up after limit
    ExplorerBlock u;
    assert(decide(u, 1, 60, 1800, 86400) == V_WAIT);
    assert(decide(u, 1, 90000, 1800, 86400) == V_GAVE_UP);
    assert(clampConfs(0) == 1 && clampConfs(500) == 100);
    assert(!strcmp(explorerFor("DGB"), "https://digiexplorer.info"));
    assert(!strcmp(explorerFor("BCH"), "https://bchexplorer.cash"));
    assert(!strcmp(explorerFor("BTC"), "https://mempool.space"));
    assert(!explorerFor("XEC")[0]);
    assert(hcukPoolWebPort("192.168.1.10", 4353) == 4350);
    assert(hcukPoolWebPort("192.168.1.10", 4333) == 4330);
    assert(hcukPoolWebPort("public-pool.io", 21496) == 0);
    assert(hcukPoolWebPort("192.168.1.10", 4343) == 4340);
    assert(hcukPoolWebPort("10.0.0.5", 4333) == 4330);
    assert(hcukPoolWebPort("172.16.0.5", 4333) == 4330);
    assert(hcukPoolWebPort("172.32.0.5", 4333) == 0);
    assert(hcukPoolWebPort("8.8.8.8", 4333) == 0);
    assert(hcukPoolWebPort("public-pool.io", 4333) == 0);
    assert(hcukPoolWebPort("192.168.1.256", 4333) == 0);
    assert(hcukPoolWebPort("192.168.1.10.example", 4333) == 0);
    assert(hcukPoolWebPort(nullptr, 4333) == 0);
    assert(validHash("00000000000000000001cfea55293b6d0be8d38c96ec93f6f86e2a1e69912190"));
    assert(!validHash("abc"));
    assert(hcukPoolSummaryPort("192.168.1.10", 4333) == 4338);
    assert(hcukPoolSummaryPort("192.168.1.10", 4343) == 4348);
    assert(hcukPoolSummaryPort("192.168.1.10", 4353) == 4358);
    assert(hcukPoolSummaryPort("public-pool.io", 4333) == 0);
    {
        JsonDocument d;
        assert(!deserializeJson(d, R"({"schema":"hcuk-cyd-summary-v1","ticker":"DGB","pool":{"blocks_found":1,"last_block":{"height":500,"timestamp":100,"finder_worker":"w","is_test":false}}})"));
        assert(summaryReportsBlock(d.as<JsonVariantConst>(), 4358, "DGB", 500));
        assert(summaryReportsBlock(d.as<JsonVariantConst>(), 4358, "?", 500));
        assert(!summaryReportsBlock(d.as<JsonVariantConst>(), 4358, "DGB", 501));
        assert(!summaryReportsBlock(d.as<JsonVariantConst>(), 4358, "DGB", 0));
        assert(!summaryReportsBlock(d.as<JsonVariantConst>(), 4338, "DGB", 500));
        assert(!summaryReportsBlock(d.as<JsonVariantConst>(), 4358, "BTC", 500));
        d["pool"]["last_block"]["is_test"] = true;
        assert(!summaryReportsBlock(d.as<JsonVariantConst>(), 4358, "DGB", 500));
        d["pool"]["last_block"] = nullptr;
        assert(!summaryReportsBlock(d.as<JsonVariantConst>(), 4358, "DGB", 500));
        assert(!deserializeJson(d, R"({"schema":"other","ticker":"DGB","pool":{"blocks_found":1,"last_block":{"height":500,"is_test":false}}})"));
        assert(!summaryReportsBlock(d.as<JsonVariantConst>(), 4358, "DGB", 500));
        assert(!deserializeJson(d, R"({"schema":"hcuk-cyd-summary-v1","ticker":"DGB","pool":{"blocks_found":0,"last_block":null}})"));
        assert(!summaryReportsBlock(d.as<JsonVariantConst>(), 4358, "DGB", 500));
    }
    printf("rc9 block-switch logic ok\n");
    return 0;
}
