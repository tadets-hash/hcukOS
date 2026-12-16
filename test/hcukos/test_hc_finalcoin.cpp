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
    printf("finalcoin: %d ok, %d failed\n", ok, bad);
    return bad ? 1 : 0;
}
