// v2 final: BCH auto-detect (bare cashaddr + coinbase text) host test
#include <stdio.h>
#include <string.h>
#include "hc_coinbase.h"
#include "hc_coin.h"
#include "hc_price.h"
using namespace hc;
static int ok = 0, bad = 0;
static void chk(bool c, const char *m) { if (c) ok++; else { bad++; printf("FAIL %s\n", m); } }
static uint8_t det(const char *host, const char *user, const char *tag, bool tpl = true)
{
    CoinSignals s;
    s.host = host; s.user = user; s.tag = tag; s.tplValid = tpl; s.height = 928000; s.totalSat = 312500000ULL;
    return detectCoin(s).id;
}
int main()
{
    chk(bareCashAddrIsBch("qpm2qsznhks23z7629mms6s4cwef74vcwvy22gdx6a"), "bare cashaddr p2pkh");
    chk(bareCashAddrIsBch("qpm2qsznhks23z7629mms6s4cwef74vcwvy22gdx6a.rig1"), "bare cashaddr with worker");
    chk(bareCashAddrIsBch("ppm2qsznhks23z7629mms6s4cwef74vcwvn0h829pq"), "bare cashaddr p2sh");
    chk(!bareCashAddrIsBch("qpm2qsznhks23z7629mms6s4cwef74vcwvy22gdx6b"), "bad checksum rejected");
    chk(!bareCashAddrIsBch("bc1qce93hy5rhg02s6aeu7mfdvxg76x66pqqtrvzs3"), "bech32 is not cashaddr");
    chk(coinFromUser("qpm2qsznhks23z7629mms6s4cwef74vcwvy22gdx6a.rig1") == COIN_BCH, "user bare cashaddr -> BCH");
    chk(det("bch.pool.example", "1Axyz.worker", "") == COIN_BCH, "host label bch");
    chk(det("solo.example", "1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2.w", "/BCHN/") == COIN_BCH, "legacy addr, coinbase /BCHN/");
    chk(det("solo.example", "1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2.w", "/Bitcoin Cash node/") == COIN_BCH, "coinbase Bitcoin Cash");
    chk(det("solo.example", "1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2.w", "/ViaBTC/Mined by x/") == COIN_UNKNOWN, "legacy addr, neutral tag stays ?");
    chk(det("solo.example", "1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2.w", "/BCHN/", false) == COIN_UNKNOWN, "no template: tag ignored");
    chk(det("pool.example", "bc1qce93hy5rhg02s6aeu7mfdvxg76x66pqqtrvzs3.SortemVenor", "/BCH/") == COIN_BTC, "address beats coinbase text");
    // rc.1 DGB glitch: a tall-but-implausible height is not taken for DGB (neutral "?")
    {
        CoinSignals s; s.tplValid = true; s.totalSat = 312500000ULL; s.payoutSpkType = SPK_P2PKH; s.nowUnix = 1797379359u;
        s.height = 16000000; chk(detectCoin(s).id != COIN_DGB, "16 M height is not DGB");
        s.height = 60000000; chk(detectCoin(s).id != COIN_DGB, "60 M height is not DGB");
        s.height = 24743410; chk(detectCoin(s).id == COIN_DGB, "today's DGB height is DGB");
        s.nowUnix = 0; s.height = 16000000; chk(detectCoin(s).id != COIN_DGB, "no clock: 16 M is not DGB");
        s.height = 24743410; chk(detectCoin(s).id == COIN_DGB, "no clock: 24.7 M is DGB");
    }
    // rc.1 item 29: Bitcoin II
    chk(coinFromTicker("BC2") == COIN_BC2 && !strcmp(coinTicker(COIN_BC2), "BC2"), "BC2 ticker");
    chk(coinFromLabel("bc2.pool.example") == COIN_BC2, "host token bc2");
    chk(coinFromLabel("Bitcoin II solo") == COIN_BC2, "name Bitcoin II");
    chk(coinFromLabel("bitcoin-ii.example") == COIN_BC2, "host bitcoin-ii");
    chk(coinFromLabel("BitcoinII") == COIN_BC2, "name BitcoinII");
    chk(coinFromLabel("pool.example") == COIN_AUTO && coinFromLabel("solo.ckpool.org") == COIN_AUTO, "neutral labels");
    chk(coinFromLabel("bitcoin.pool") == COIN_BTC, "bitcoin label stays BTC");
    chk(coinFromUser("bc1qce93hy5rhg02s6aeu7mfdvxg76x66pqqtrvzs3.w") == COIN_BTC, "BTC address never BC2");
    chk(det("pool.example", "bc1qce93hy5rhg02s6aeu7mfdvxg76x66pqqtrvzs3.w", "/BC2/") == COIN_BTC, "BTC address beats BC2 coinbase text");
    chk(det("pool.example", "1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2.w", "/BC2/") == COIN_BC2, "legacy addr, coinbase /BC2/");
    chk(!strcmp(geckoId(COIN_BC2), "bitcoinii"), "BC2 gecko id");
    // rc.1 item 29: Bellatrix pool 1 real template (host 192.168.50.250, legacy address, height 66416,
    // reward 50.00007578, coinbase "ckpool /AxeBC2/", p2pkh + witness commitment)
    {
        CoinSignals s; s.host = "192.168.50.250"; s.user = "17EPi32vLqFF9V4AQP8AL.Bellatrix"; s.tag = "ckpool /AxeBC2/";
        s.tplValid = true; s.height = 66416; s.totalSat = 5000007578ULL; s.payoutSpkType = SPK_P2PKH; s.witnessCommit = true;
        s.nowUnix = 1797379359u;
        chk(detectCoin(s).id == COIN_BC2, "Bellatrix BC2 template -> BC2");
        s.nowUnix = 0; chk(detectCoin(s).id == COIN_BC2, "Bellatrix BC2 template, clock not synced -> BC2");
        s.nowUnix = 1797379359u; s.tag = "ckpool /axebc2/"; chk(detectCoin(s).id == COIN_BC2, "coinbase axebc2 lower case");
        // a BTC template with the same shape but no BC2 text is never BC2
        s.tag = "/ViaBTC/"; s.height = 928000; s.totalSat = 312500000ULL;
        chk(detectCoin(s).id != COIN_BC2, "BTC-like template without BC2 text is not BC2");
    }
    // v2.1.0-rc3: "5tratumOS" in a StratumOS coinbase tag is the pool software, not the 5TRAT coin
    // (Tabit P1 "David" = AxeBCH on StratumOS: legacy address, pool name "David", coin set to Auto)
    {
        const char *tag = "ckpool!/mined by WillItMod on 5tratumOS/";
        CoinSignals s; s.host = "192.168.50.250"; s.name = "David"; s.user = "1A1zP1eP5QGefi2DMPTfTL5SLmv7DivfNa.Tabit";
        s.tag = tag; s.tplValid = true; s.height = 928000; s.totalSat = 312500000ULL; s.payoutSpkType = SPK_P2PKH;
        CoinResult r = detectCoin(s);
        chk(r.id != COIN_5TRAT, "rc3: StratumOS 5tratumOS tag is not 5TRAT");
        chk(r.id == COIN_UNKNOWN, "rc3: StratumOS 5tratumOS tag, legacy addr, Auto -> ? (unknown)");
        s.override_ = COIN_BCH; r = detectCoin(s);
        chk(r.id == COIN_BCH && r.src == CSRC_MANUAL, "rc3: StratumOS template with manual BCH -> BCH (manual)");
        chk(coinFromLabel(tag) == COIN_AUTO, "rc3: coinFromLabel(5tratumOS tag) is no hint");
        chk(coinFromLabel("5tratumOS") == COIN_AUTO && coinFromLabel("5tratum") == COIN_AUTO, "rc3: 5tratumOS / 5tratum are no 5TRAT hint");
        chk(coinFromLabel("mined by WillItMod on 5TRATUMOS") == COIN_AUTO, "rc3: upper-case 5TRATUMOS is no 5TRAT hint");
        // explicit 5TRAT labels still detected
        chk(coinFromLabel("5TRAT") == COIN_5TRAT, "rc3: label 5TRAT");
        chk(coinFromLabel("/5TRAT/") == COIN_5TRAT, "rc3: label /5TRAT/");
        chk(coinFromLabel("5trat-solo") == COIN_5TRAT, "rc3: label 5trat-solo");
        chk(coinFromLabel("5trat_pool") == COIN_5TRAT, "rc3: label 5trat_pool");
        chk(coinFromLabel("pool.5trat.com") == COIN_5TRAT, "rc3: host pool.5trat.com");
        s.override_ = COIN_AUTO; s.tag = ""; s.name = "5TRAT solo";
        chk(detectCoin(s).id == COIN_5TRAT, "rc3: pool name 5TRAT solo -> 5TRAT");
        s.name = "David"; s.tag = "ckpool!/5TRAT/";
        chk(detectCoin(s).id == COIN_5TRAT, "rc3: coinbase /5TRAT/ -> 5TRAT");
        s.tag = ""; s.host = "5trat-solo.example";
        chk(detectCoin(s).id == COIN_5TRAT, "rc3: host 5trat-solo -> 5TRAT");
    }
    printf("finalcoin: %d ok, %d failed\n", ok, bad);
    return bad ? 1 : 0;
}
