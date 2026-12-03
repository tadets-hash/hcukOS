// hcukOS beta6 host tests: per-pool coin detection (manual override, pool name / address hints,
// chain data on real mainnet coinbases), coin units, "reset history keeps the all-time best".
// run: test/hcukos/run_tests.sh
#include <stdio.h>
#include <string.h>
#include <string>
#include "hc_core.h"
#include "hc_coinbase.h"
#include "hc_coin.h"
#include "cb_vectors.h"

static int g_ok = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_ok++; else { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace hc;

static CoinSignals fromVec(const CbVec &v, uint32_t now, const char *host = "", const char *name = "", const char *user = "")
{
    TplInfo t;
    CHECK(decodeTemplate(v.cb1, v.cb2, v.en1, v.en2, t));
    CoinSignals s;
    s.host = host; s.name = name; s.user = user;
    s.tplValid = true; s.height = t.height; s.totalSat = t.totalSat;
    s.payoutSpkType = spkType(t.payoutSpk, t.payoutSpkLen);
    s.witnessCommit = t.witnessCommit;
    s.nowUnix = now;
    return s;
}

int main()
{
    // tickers / ids
    CHECK(coinFromTicker("auto") == COIN_AUTO);
    CHECK(coinFromTicker("Auto") == COIN_AUTO);
    CHECK(coinFromTicker("btc") == COIN_BTC);
    CHECK(coinFromTicker("XEC") == COIN_XEC);
    CHECK(coinFromTicker("aur") == COIN_AUR);
    CHECK(coinFromTicker("DOGE") == -1);
    CHECK(!strcmp(coinTicker(COIN_NMC), "NMC"));
    CHECK(!strcmp(coinTicker(COIN_UNKNOWN), "?"));
    for (int i = COIN_BTC; i < COIN_COUNT; i++) CHECK(coinFromTicker(coinTicker(i)) == i); // all 8 round-trip
    CHECK(coinUnitsPerCoin(COIN_BTC) == 100000000ULL && coinUnitsPerCoin(COIN_XEC) == 100 && coinUnitsPerCoin(COIN_PPC) == 1000000);

    // real mainnet coinbases (all have the witness commitment)
    int nReal = 0;
    for (const CbVec &v : CB_VECS) {
        if (strncmp(v.name, "real", 4)) continue;
        nReal++;
        TplInfo t;
        CHECK(decodeTemplate(v.cb1, v.cb2, v.en1, v.en2, t));
        CHECK(t.witnessCommit);
        // Dec 2026 (clock synced) and no clock: BTC through witness commitment + subsidy
        CoinResult r = detectCoin(fromVec(v, 1796000000u));
        CHECK(r.id == COIN_BTC && r.src == CSRC_WITNESS);
        r = detectCoin(fromVec(v, 0));
        CHECK(r.id == COIN_BTC);
        // clock says 2020: height 978k is impossible for BTC then -> ambiguous
        r = detectCoin(fromVec(v, 1590000000u));
        CHECK(r.id == COIN_UNKNOWN);
        // pool name wins over chain data; manual wins over everything
        r = detectCoin(fromVec(v, 1796000000u, "stratum.example.com", "BCH solo"));
        CHECK(r.id == COIN_BCH && r.src == CSRC_NAME);
        CoinSignals s = fromVec(v, 1796000000u);
        s.override_ = COIN_NMC;
        r = detectCoin(s);
        CHECK(r.id == COIN_NMC && r.src == CSRC_MANUAL);
        // fees above 10 BTC are not "subsidy + fees": ambiguous
        s = fromVec(v, 1796000000u);
        s.totalSat = btcSubsidy(s.height) + 2000000000ULL;
        CHECK(detectCoin(s).id == COIN_UNKNOWN);
        // reward below the subsidy cannot be BTC
        s.totalSat = btcSubsidy(s.height) - 1;
        CHECK(detectCoin(s).id == COIN_UNKNOWN);
    }
    CHECK(nReal >= 6);

    // legacy-only coinbase without witness commitment: BTC / BCH / XEC / NMC look the same -> "?"
    {
        CoinSignals s;
        s.tplValid = true; s.height = 978000; s.totalSat = 312600000; s.payoutSpkType = SPK_P2PKH; s.witnessCommit = false; s.nowUnix = 1796000000;
        CHECK(detectCoin(s).id == COIN_UNKNOWN);
        s.user = "bitcoincash:qpm2qsznhks23z7629mms6s4cwef74vcwvy22gdx6a.rig1";
        CHECK(detectCoin(s).id == COIN_BCH);
        s.user = "ecash:qz2708636snqhsxu8wnlka78h6fdp77ar59jrf5035.x";
        CHECK(detectCoin(s).id == COIN_XEC);
        // segwit payout without commitment still counts (p2wpkh exists only on segwit chains)
        s.user = ""; s.payoutSpkType = SPK_P2WPKH;
        CHECK(detectCoin(s).id == COIN_BTC);
    }
    // no template yet, no hint: "?"
    { CoinSignals s; CHECK(detectCoin(s).id == COIN_UNKNOWN); }
    // DigiByte: only chain tall enough
    { CoinSignals s; s.tplValid = true; s.height = 22800000; s.totalSat = 27000000000ULL; s.payoutSpkType = SPK_P2PKH;
      CoinResult r = detectCoin(s); CHECK(r.id == COIN_DGB && r.src == CSRC_CHAIN); }

    // pool name / host hints (tokens, not substrings of random words)
    CHECK(coinFromLabel("solo.ckpool.org") == COIN_AUTO);
    CHECK(coinFromLabel("btc.viabtc.com") == COIN_BTC);
    CHECK(coinFromLabel("bch.viabtc.com") == COIN_BCH);
    CHECK(coinFromLabel("pool.bitcoincash.example") == COIN_BCH);
    CHECK(coinFromLabel("Litecoin Cash pool") == COIN_AUTO); // "Litecoin Cash" with a space is not a token we know
    CHECK(coinFromLabel("lcc-pool.example.org") == COIN_LCC);
    CHECK(coinFromLabel("ecash.example.com") == COIN_XEC);
    CHECK(coinFromLabel("xec.pool") == COIN_XEC);
    CHECK(coinFromLabel("dgb-sha.pool.org") == COIN_DGB);
    CHECK(coinFromLabel("digibyte.example") == COIN_DGB);
    CHECK(coinFromLabel("peercoin.pool") == COIN_PPC);
    CHECK(coinFromLabel("ppc.zpool.ca") == COIN_PPC);
    CHECK(coinFromLabel("nmc.example") == COIN_NMC);
    CHECK(coinFromLabel("namecoin-pool.io") == COIN_NMC);
    CHECK(coinFromLabel("aur.example.net") == COIN_AUR);
    CHECK(coinFromLabel("laurel.example.net") == COIN_AUTO); // "aur" inside a word is not a hint
    CHECK(coinFromLabel("") == COIN_AUTO && coinFromLabel(nullptr) == COIN_AUTO);

    // address prefix of the stratum user
    CHECK(coinFromUser("bc1qar0srrr7xfkvy5l643lydnw9re59gtzzwf5mdq.worker") == COIN_BTC);
    CHECK(coinFromUser("BC1QAR0SRRR7XFKVY5L643LYDNW9RE59GTZZWF5MDQ") == COIN_BTC);
    CHECK(coinFromUser("dgb1qw508d6qejxtdg4y5r3zarvary0c5xw7k8pywfh.w1") == COIN_DGB);
    CHECK(coinFromUser("DBcbpZCS3QgRTqrp4YDB7cD3EMh7GBdbZd.w") == COIN_DGB);          // base58 'D...' 34 chars
    CHECK(coinFromUser("1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2.rig") == COIN_AUTO);       // BTC legacy: ambiguous
    CHECK(coinFromUser("3J98t1WpEZ73CNmQviecrnyiWrnqRhWNLy") == COIN_AUTO);
    CHECK(coinFromUser("MyWorkerNameThatIsNotAnAddress") == COIN_AUTO);
    CHECK(coinFromUser("Dshort.rig") == COIN_AUTO);
    CHECK(coinFromUser("PHXmpDuzzSDnkTbKH2gWzmf9wYU3kdJcGw.x") == COIN_PPC);
    CHECK(coinFromUser("NHVDhQUK3MnNhBcMtyGp6gCjKXxqJ6bLdg.x") == COIN_NMC);

    // units -> coins
    CHECK((double) 312500000ULL / coinUnitsPerCoin(COIN_BTC) == 3.125);
    CHECK((double) 312500000ULL / coinUnitsPerCoin(COIN_XEC) == 3125000.0);

    // btc subsidy + height plausibility
    CHECK(btcSubsidy(0) == 5000000000ULL && btcSubsidy(210000) == 2500000000ULL && btcSubsidy(978515) == 312500000ULL);
    CHECK(btcHeightPlausible(978000, 1796000000u) && !btcHeightPlausible(500000, 1796000000u) && btcHeightPlausible(1, 0));

    // "Reset best-share history" keeps the all-time best, "Reset all-time best" clears it
    {
        BestStore b;
        b.reset();
        b.record(5e9, 1796000000u, 1, 0, 0, 100);
        b.record(7e9, 1796000100u, 2, 1, 0, 200);
        b.record(3e9, 1796000200u, 2, 1, 0, 300);
        CHECK(b.allTime.diff == 7e9 && b.top[0].diff == 7e9 && b.top[2].diff == 3e9);
        b.resetKeepAllTime(true);
        CHECK(b.allTime.diff == 7e9 && b.allTime.uptime == 200 && b.allTime.pool == 2);
        CHECK(b.top[0].diff == 0 && b.hourly[(1796000000u / 3600) % BEST_HOURS].diff == 0);
        CHECK(b.valid());
        b.record(1e6, 1796000300u, 0, 0, 0, 10); // a smaller share does not replace it
        CHECK(b.allTime.diff == 7e9 && b.top[0].diff == 1e6);
        b.resetKeepAllTime(false);
        CHECK(b.allTime.diff == 0 && b.top[0].diff == 0 && b.valid());
    }
    printf("beta6: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
