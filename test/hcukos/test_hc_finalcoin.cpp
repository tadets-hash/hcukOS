// v2 final: BCH auto-detect (bare cashaddr + coinbase text) host test
#include <stdio.h>
#include <string.h>
#include "hc_coinbase.h"
#include "hc_coin.h"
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
    printf("finalcoin: %d ok, %d failed\n", ok, bad);
    return bad ? 1 : 0;
}
