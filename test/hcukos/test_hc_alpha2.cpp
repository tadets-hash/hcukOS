// hcukOS v2.0.0-alpha.2 host tests:
//  1. the ticker follows the live pool (DGB -> AUR switch, failover, stale name / template), AUR chain detection
//  2. session best resets at boot (history seeding / all-time never leak into it)
//  3. multi-coin price rows, paging, CoinGecko fallback parsing (GBP, USD fallback, none)
#include <stdio.h>
#include <string.h>
#include "hc_core.h"
#include "hc_coinbase.h"
#include "hc_coin.h"
#include "hc_v2.h"
#include "hc_price.h"

static int g_ok = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_ok++; else { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace hc;

// what the firmware does every few seconds for one connection
struct Conn { char lastHost[64] = "", lastUser[64] = ""; bool tplValid = false; uint32_t height = 0; uint64_t totalSat = 0; };
static CoinResult refresh(Conn &c, const char *host, const char *user, const char *name, int ovr, uint32_t now)
{
    if (coinConnChanged(c.lastHost, sizeof c.lastHost, c.lastUser, sizeof c.lastUser, host, user)) c.tplValid = false; // templateClear
    CoinSignals s;
    s.host = host; s.user = user; s.name = name; s.override_ = ovr; s.nowUnix = now;
    s.tplValid = c.tplValid; s.height = c.height; s.totalSat = c.totalSat; s.payoutSpkType = SPK_P2PKH;
    return detectCoin(s);
}

int main()
{
    const uint32_t NOW = 1796800000u; // 2026-12-09
    const char *dgbUser = "DBcbpZCS3QgRTqrp4YDB7cD3EMh7GBdbZd.Tabit";
    const char *aurUser = "AaBcDeFgHiJkMnPqRsTuVwXyZ12345678.Tabit"; // base58 'A...', 33 chars before the worker
    // ---- 1. pool switch DGB -> AUR
    {
        Conn c;
        c.tplValid = true; c.height = 25400000; c.totalSat = 27000000000ULL; // a DGB job
        CoinResult r = refresh(c, "dgb.pool.example", dgbUser, "DGB solo", 0, NOW);
        CHECK(r.id == COIN_DGB);
        // the user edits the pool: new host + user, the OLD template (height 25.4 M) is still cached, name left at "DGB solo"
        r = refresh(c, "aur.pool.example", aurUser, "DGB solo", 0, NOW);
        CHECK(c.tplValid == false);            // stale template dropped on the connection change
        CHECK(r.id == COIN_AUR && r.src == CSRC_ADDR); // the payout address beats the stale label
        // the new job arrives: AUR chain, 5.98 M blocks, 0.625 AUR reward
        c.tplValid = true; c.height = 5977600; c.totalSat = 62500000ULL;
        r = refresh(c, "aur.pool.example", aurUser, "DGB solo", 0, NOW);
        CHECK(r.id == COIN_AUR);
        // tags written to best-share records follow the ticker
        uint32_t tag = shareTag(r.id, 3);
        ShareRec rec{}; rec.rsv = tag;
        CHECK(shareHasCoin(rec) && shareCoin(rec) == COIN_AUR);
        // and back to DGB
        c.tplValid = true; c.height = 25400000; c.totalSat = 27000000000ULL;
        r = refresh(c, "dgb.pool.example", dgbUser, "", 0, NOW);
        CHECK(r.id == COIN_DGB);
    }
    // AUR with no label and no address hint: the chain decides (alpha.1 called every chain > 3 M blocks "DGB")
    {
        CoinSignals s; s.tplValid = true; s.height = 5977600; s.totalSat = 62500000ULL; s.payoutSpkType = SPK_P2PKH; s.nowUnix = NOW;
        CHECK(detectCoin(s).id == COIN_AUR && detectCoin(s).src == CSRC_CHAIN);
        s.nowUnix = 0; // clock not synced: plausible range only
        CHECK(detectCoin(s).id == COIN_AUR);
        s.height = 25400000; s.nowUnix = NOW; s.totalSat = 27000000000ULL;
        CHECK(detectCoin(s).id == COIN_DGB);
        s.height = 3100000; s.totalSat = 62500000ULL; // neither (not AUR-like for today's chain, not DGB-tall)
        CHECK(detectCoin(s).id != COIN_DGB);
    }
    // failover: the connection moves to a backup of another coin -> ticker follows, template dropped
    {
        Conn c; c.tplValid = true; c.height = 5977600; c.totalSat = 62500000ULL;
        CHECK(refresh(c, "aur.pool.example", aurUser, "", 0, NOW).id == COIN_AUR);
        CoinResult r = refresh(c, "bch.backup.example", "bitcoincash:qqqq.w", "", 0, NOW);
        CHECK(c.tplValid == false && r.id == COIN_BCH);
        // same connection data again: nothing changes, template kept
        c.tplValid = true;
        refresh(c, "bch.backup.example", "bitcoincash:qqqq.w", "", 0, NOW);
        CHECK(c.tplValid == true);
    }
    // manual override still wins; label and address agreeing keeps the label source
    {
        Conn c;
        CHECK(refresh(c, "aur.pool.example", aurUser, "", COIN_DGB, NOW).id == COIN_DGB);
        CHECK(refresh(c, "aur.pool.example", aurUser, "AUR pool", 0, NOW).src == CSRC_NAME);
        CHECK(refresh(c, "x.example", "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4.w", "", 0, NOW).id == COIN_BTC);
    }
    // connection strings longer than the buffers do not look "changed" on every call
    {
        char lh[8] = "", lu[8] = "";
        CHECK(coinConnChanged(lh, 8, lu, 8, "averylonghostname", "averylongusername"));
        CHECK(!coinConnChanged(lh, 8, lu, 8, "averylonghostname", "averylongusername"));
    }

    // ---- 2. session best resets at boot
    {
        BestPair run1;
        run1.seedAllTime(271000000ULL);          // all-time best loaded from NVS / history migration
        CHECK(run1.session == 0 && run1.allTime == 271000000ULL);
        run1.onShare(5e6);
        CHECK(run1.session == 5000000ULL && run1.allTime == 271000000ULL);
        run1.onShare(300e6);
        CHECK(run1.session == 300000000ULL && run1.allTime == 300000000ULL);
        // reboot: a new run seeds the all-time best again, the session starts at 0
        BestPair run2;
        run2.seedAllTime(run1.allTime);
        CHECK(run2.session == 0 && run2.allTime == 300000000ULL && run2.session != run2.allTime);
        run2.seedAllTime(100);                   // a lower seed never lowers it
        CHECK(run2.allTime == 300000000ULL && run2.session == 0);
    }

    // ---- 3. multi-coin rows
    {
        CoinChanIn in[6] = {
            {COIN_BTC, 90, 960000}, {COIN_BTC, 100, 960001}, {COIN_AUR, 260, 5977600}, {COIN_DGB, 130, 25400000},
            {COIN_AUR, 0, 5977000}, {COIN_UNKNOWN, 200, 0}};
        CoinRowOut rows[COIN_ROWS_MAX];
        int n = buildCoinRows(in, 6, rows, COIN_ROWS_MAX);
        CHECK(n == 3);
        CHECK(rows[0].coin == COIN_AUR && rows[0].sharePermille == 260 && rows[0].height == 5977600 && rows[0].nConn == 1); // offline conn ignored
        CHECK(rows[1].coin == COIN_BTC && rows[1].sharePermille == 190 && rows[1].nConn == 2 && rows[1].height == 960001);
        CHECK(rows[2].coin == COIN_DGB && rows[2].sharePermille == 130);
        // one coin
        CoinChanIn one[2] = {{COIN_BTC, 500, 960000}, {COIN_BTC, 500, 960000}};
        CHECK(buildCoinRows(one, 2, rows, COIN_ROWS_MAX) == 1 && rows[0].sharePermille == 1000);
        // six coins -> two pages (3 + 3); five -> 3 + 2; three -> one page
        CoinChanIn six[6];
        for (int i = 0; i < 6; i++) six[i] = {COIN_BTC + i, 100 + i * 10, (uint32_t) (1000 + i)};
        CHECK(buildCoinRows(six, 6, rows, COIN_ROWS_MAX) == 6 && rows[0].coin == COIN_BTC + 5);
        int f, c;
        CHECK(coinPageCount(0) == 1 && coinPageCount(1) == 1 && coinPageCount(3) == 1 && coinPageCount(4) == 2 && coinPageCount(6) == 2);
        coinPageRange(6, 0, &f, &c); CHECK(f == 0 && c == 3);
        coinPageRange(6, 1, &f, &c); CHECK(f == 3 && c == 3);
        coinPageRange(5, 1, &f, &c); CHECK(f == 3 && c == 2);
        coinPageRange(4, 1, &f, &c); CHECK(f == 3 && c == 1);
        coinPageRange(4, 7, &f, &c); CHECK(f == 3 && c == 1); // page clamped
        coinPageRange(3, 1, &f, &c); CHECK(f == 0 && c == 3);
    }
    // ---- CoinGecko fallback
    {
        const char *body = "{\"auroracoin\":{\"gbp\":0.0139,\"usd\":0.0186,\"eur\":0.0159},\"digibyte\":{\"usd\":0.0091},\"ecash\":{}}";
        bool usd = true;
        double p = parseGeckoPrice(body, COIN_AUR, "gbp", &usd);
        CHECK(p > 0.0138 && p < 0.0140 && !usd);
        p = parseGeckoPrice(body, COIN_DGB, "gbp", &usd);   // no GBP -> USD
        CHECK(p > 0.0090 && p < 0.0092 && usd);
        CHECK(parseGeckoPrice(body, COIN_XEC, "gbp", &usd) == 0);   // listed without a price
        CHECK(parseGeckoPrice(body, COIN_BTC, "gbp", &usd) == 0);   // not in the answer
        CHECK(parseGeckoPrice("not json", COIN_AUR, "gbp", &usd) == 0);
        CHECK(parseGeckoPrice("{\"auroracoin\":{\"usd\":3}}", COIN_AUR, "eur", &usd) == 3 && usd); // integer price
        CHECK(!strcmp(geckoId(COIN_AUR), "auroracoin") && !strcmp(geckoId(COIN_BTC), "bitcoin") && geckoId(COIN_UNKNOWN)[0] == 0);
        CHECK(coinFromGeckoId("digibyte") == COIN_DGB && coinFromGeckoId("nope") == -1);
        char b[80];
        priceStateText(PS_NONE, "AUR", "", b, sizeof b);
        CHECK(strstr(b, "AUR") && strstr(b, "Coinbase") && strstr(b, "CoinGecko"));
        priceStateText(PS_OK, "AUR", "CoinGecko", b, sizeof b);
        CHECK(!strcmp(b, "CoinGecko spot"));
    }
    // ---- block-found alert / record / simulated block use the LIVE ticker of the connected pool
    {
        // coin id of each connection as the detection reports it right now (the firmware reads s_coinId at share time)
        int liveCoin[6] = {COIN_DGB, COIN_DGB, COIN_UNKNOWN, COIN_UNKNOWN, COIN_UNKNOWN, COIN_UNKNOWN};
        auto record = [&](int ch, uint8_t host) { ShareRec r{}; r.rsv = liveShareTag(liveCoin[ch], host); return r; };
        ShareRec a = record(0, 2);
        CHECK(shareHasCoin(a) && shareCoin(a) == COIN_DGB && ((a.rsv >> 8) & 0xff) == 2);
        liveCoin[0] = COIN_AUR;                     // pool switched DGB -> AUR: the very next record is AUR
        ShareRec b = record(0, 2);
        CHECK(shareCoin(b) == COIN_AUR && ((b.rsv >> 8) & 0xff) == 2);
        CHECK(coinTicker(shareCoin(b))[0] == 'A');
        // unknown coin: host index only, no coin
        ShareRec u = record(2, 5);
        CHECK(!shareHasCoin(u) && ((u.rsv >> 8) & 0xff) == 5);
        // the simulated block goes through the connection with the largest share (the AUR one), not "connection 0"
        CoinChanIn in[3] = {{COIN_DGB, 100, 25400000}, {COIN_AUR, 800, 5977600}, {COIN_BTC, 100, 960000}};
        CoinRowOut rows[COIN_ROWS_MAX];
        int n = buildCoinRows(in, 3, rows, COIN_ROWS_MAX);
        int mainCh[COIN_ROWS_MAX], chOf[3] = {0, 1, 2};
        for (int k = 0; k < n; k++) for (int i = 0; i < 3; i++) if (in[i].coin == rows[k].coin) mainCh[k] = chOf[i];
        int simCh = simBlockChannel(mainCh, n);
        CHECK(simCh == 1 && in[simCh].coin == COIN_AUR);
        CHECK(simBlockChannel(mainCh, 0) == 0);
        // the real alert path: AUR network difficulty (nbits 0x1b00ffff = 65 536) is above 0, a 1.01x share is a possible block
        CHECK(isPossibleBlock(66000.0, alertNetDiff(66000.0, 0x1b00ffff)));
    }
    printf("alpha2: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
