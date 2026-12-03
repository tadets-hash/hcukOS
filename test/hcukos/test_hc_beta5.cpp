// hcukOS beta5 host tests: coinbase template decoder on real mainnet coinbases (OCEAN, Foundry,
// SpiderPool, AntPool + taproot / witness-serialized / p2pk / text OP_RETURN variants), address
// encoding, best-share v1 -> v2 migration + history export, alert decisions, quiet hours, chart
// history rings, block odds.
// run: test/hcukos/run_tests.sh
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "hc_core.h"
#include "hc_coinbase.h"
#include "hc_addr.h"
#include "cb_vectors.h"

extern "C" bool (*b58_sha256_impl)(void *, const void *, size_t);

static int g_ok = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_ok++; else { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

// ---- minimal SHA-256 for base58check on the host (firmware uses mbedtls)
namespace sha {
static const uint32_t K[64] = {
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
static uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static void hash(const uint8_t *m, size_t len, uint8_t out[32])
{
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::vector<uint8_t> d(m, m + len);
    d.push_back(0x80);
    while (d.size() % 64 != 56) d.push_back(0);
    uint64_t bits = (uint64_t) len * 8;
    for (int i = 7; i >= 0; i--) d.push_back((uint8_t) (bits >> (8 * i)));
    for (size_t o = 0; o < d.size(); o += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++) w[i] = (d[o+4*i]<<24)|(d[o+4*i+1]<<16)|(d[o+4*i+2]<<8)|d[o+4*i+3];
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = ror(w[i-15],7)^ror(w[i-15],18)^(w[i-15]>>3), s1 = ror(w[i-2],17)^ror(w[i-2],19)^(w[i-2]>>10);
            w[i] = w[i-16]+s0+w[i-7]+s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],e4=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t S1=ror(e,6)^ror(e,11)^ror(e,25), ch=(e&f)^(~e&g), t1=hh+S1+ch+K[i]+w[i];
            uint32_t S0=ror(a,2)^ror(a,13)^ror(a,22), mj=(a&b)^(a&c)^(b&c), t2=S0+mj;
            hh=g; g=f; f=e; e=e4+t1; e4=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=e4;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
    }
    for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) out[4*i+j] = (uint8_t) (h[i] >> (24 - 8*j));
}
}
static bool hostSha(void *digest, const void *data, size_t len) { sha::hash((const uint8_t *) data, len, (uint8_t *) digest); return true; }

static void hex(const uint8_t *d, int n, char *out) { for (int i = 0; i < n; i++) sprintf(out + 2 * i, "%02x", d[i]); out[2 * n] = 0; }

static void testCoinbase()
{
    b58_sha256_impl = hostSha;
    // sha256("abc")
    uint8_t dg[32]; char hx[65];
    hostSha(dg, "abc", 3); hex(dg, 32, hx);
    CHECK(strcmp(hx, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    int n = sizeof(CB_VECS) / sizeof(CB_VECS[0]);
    for (int i = 0; i < n; i++) {
        const CbVec &v = CB_VECS[i];
        hc::TplInfo t;
        bool ok = hc::decodeTemplate(v.cb1, v.cb2, v.en1, v.en2, t);
        int f0 = g_fail;
        CHECK(ok && t.ok);
        CHECK(t.height == v.height);
        CHECK(t.totalSat == v.total);
        CHECK(t.nOut == v.nOut);
        CHECK(t.nOpReturn == v.nOpRet);
        CHECK(t.payoutIdx == v.payoutIdx);
        CHECK(t.payoutSat == v.payoutSat);
        CHECK(t.segwitMarker == v.seg);
        CHECK(strcmp(hc::spkTypeName(hc::spkType(t.payoutSpk, t.payoutSpkLen)), v.payoutType) == 0);
        char addr[100];
        bool aok = hc::spkToAddress(t.payoutSpk, t.payoutSpkLen, addr, sizeof(addr));
        CHECK(aok == (v.payoutAddr[0] != 0));
        CHECK(strcmp(addr, v.payoutAddr) == 0);
        CHECK(strcmp(t.tag, v.tag) == 0);
        char od[200];
        hex(t.opData, t.opLen, od);
        CHECK(strcmp(od, v.opHex) == 0);
        CHECK(t.opSat == v.opSat);
        char sa[40], lab[120];
        hc::shortAddr(addr, sa, sizeof(sa));
        hc::opReturnLabel(t.opData, t.opLen, lab, sizeof(lab));
        printf("  %-36s h=%u reward=%.8f BTC outs=%d payout#%d %s %s %.8f | tag \"%s\" | op \"%s\"%s\n", v.name, t.height,
               t.totalSat / 1e8, t.nOut, t.payoutIdx, hc::spkTypeName(hc::spkType(t.payoutSpk, t.payoutSpkLen)), sa,
               t.payoutSat / 1e8, t.tag, lab, g_fail != f0 ? "   <-- FAILED" : "");
    }
    // labels
    const uint8_t wc[] = {0xaa, 0x21, 0xa9, 0xed, 0x12, 0x34, 0x56, 0x78};
    char lab[120];
    hc::opReturnLabel(wc, sizeof(wc), lab, sizeof(lab));
    CHECK(strcmp(lab, "witness commitment aa21a9ed123456...") == 0);
    hc::opReturnLabel((const uint8_t *) "hcukOS rocks!", 13, lab, sizeof(lab));
    CHECK(strcmp(lab, "hcukOS rocks!") == 0);
    char sa[40];
    hc::shortAddr("bc1p0xlxvlhemja6c4dqv22uapctqupfhlxm9h8z3k2e72q4k9hcz7vqzk5jj0", sa, sizeof(sa));
    CHECK(strcmp(sa, "bc1p0xlx...zk5jj0") != 0); // 7 chars at the end
    CHECK(strcmp(sa, "bc1p0xlx...vqzk5jj0") != 0);
    CHECK(strcmp(sa, "bc1p0xlx...qzk5jj0") == 0);
    // malformed input never crashes / never ok
    hc::TplInfo t;
    CHECK(!hc::decodeTemplate("", "", 4, 8, t));
    CHECK(!hc::decodeTemplate("zz", "00", 4, 8, t));
    std::string cut(CB_VECS[0].cb2);
    cut.resize(cut.size() / 2 & ~1u);
    CHECK(!hc::decodeTemplate(CB_VECS[0].cb1, cut.c_str(), 4, 8, t));
    CHECK(!hc::decodeTemplate(CB_VECS[0].cb1, "0", 4, 8, t));
    // truncating at every even length must never read out of bounds or claim success wrongly
    std::string full(CB_VECS[1].cb2);
    int okCount = 0;
    for (size_t l = 0; l < full.size(); l += 2) {
        std::string p = full.substr(0, l);
        okCount += hc::decodeTemplate(CB_VECS[1].cb1, p.c_str(), 4, 8, t) ? 1 : 0;
    }
    CHECK(okCount <= 4); // only a cut inside nLockTime (not parsed) may still decode
    // without sha the base58 forms are refused, segwit still works
    b58_sha256_impl = nullptr;
    char a2[100];
    uint8_t p2pkh[25] = {0x76, 0xa9, 0x14};
    p2pkh[23] = 0x88; p2pkh[24] = 0xac;
    CHECK(!hc::spkToAddress(p2pkh, 25, a2, sizeof(a2)) && a2[0] == 0);
    b58_sha256_impl = hostSha;
    CHECK(hc::spkToAddress(p2pkh, 25, a2, sizeof(a2)) && strcmp(a2, "1111111111111111111114oLvT2") == 0);
    CHECK(!hc::spkToAddress(p2pkh, 25, a2, 10));
}

static void testMigration()
{
    hc::BestStoreV1 v1;
    memset(&v1, 0, sizeof(v1));
    v1.magic = hc::BEST_MAGIC; v1.version = 1;
    v1.allTime = {5e9, 1764000000u, 0, 2, 3};
    v1.top[0] = v1.allTime;
    v1.top[1] = {1e9, 1764100000u, 1, 4, 1};
    v1.daily[3] = v1.top[1];
    v1.hourly[7] = {2e6, 1764200000u, 0, 0, 2};
    CHECK(sizeof(hc::BestStoreV1) == 8 + 16 * (24 + 32 + 53 + 10 + 1));
    CHECK(sizeof(hc::BestStore) == 8 + 24 * (24 + 32 + 53 + 10 + 1));
    hc::BestStore b;
    hc::migrateBestV1(v1, b);
    CHECK(b.valid());
    CHECK(b.allTime.diff == 5e9 && b.allTime.slot == 2 && b.allTime.worker == 3 && b.allTime.uptime == 0);
    CHECK(b.top[1].diff == 1e9 && b.top[1].pool == 1 && b.top[1].slot == 4);
    CHECK(b.hourly[7].diff == 2e6 && b.hourly[7].uptime == 0);
    // new shares carry uptime
    CHECK(b.record(7e9, 1764300000u, 0, 1, 2, 3725));
    CHECK(b.allTime.diff == 7e9 && b.allTime.uptime == 3725 && b.top[0].uptime == 3725);
    hc::ShareRec h[200];
    int n = hc::bestHistory(b, h, 200);
    CHECK(n == 4); // 7e9, 2e6, 1e9, 5e9 (dupes in top/daily/weekly dropped)
    for (int i = 1; i < n; i++) CHECK(h[i - 1].ts >= h[i].ts);
    CHECK(h[0].diff == 7e9 && h[n - 1].diff == 5e9);
    CHECK(hc::bestHistory(b, h, 2) == 2);
}

static void testAlerts()
{
    hc::AlertDecider d;
    const double net = 1.5e14;
    CHECK(d.decide(2e14, net, 1e9, 1e8, true, 1000, true, hc::BEST_ALERT_ALLTIME_24H) == hc::ALERT_POSSIBLE_BLOCK);
    CHECK(d.decide(net, net, 1e9, 1e8, true, 1000, true, 2) == hc::ALERT_POSSIBLE_BLOCK);      // equal counts
    CHECK(d.decide(2e14, net, 1e9, 1e8, true, 1000, false, 2) == hc::ALERT_BEST_ALL);          // block alert off
    CHECK(d.decide(2e14, 0, 1e9, 1e8, true, 1000, true, 2) == hc::ALERT_BEST_ALL);             // net unknown
    CHECK(d.decide(2e9, net, 1e9, 1e8, true, 1000, true, hc::BEST_ALERT_OFF) == hc::ALERT_NONE);
    CHECK(d.decide(2e9, net, 1e9, 1e8, true, 1000, true, hc::BEST_ALERT_ALLTIME) == hc::ALERT_BEST_ALL);
    CHECK(d.decide(2e9, net, 0, 0, true, 1000, true, 2) == hc::ALERT_NONE);                    // fresh device
    CHECK(d.decide(5e8, net, 1e9, 1e8, true, 1000, true, hc::BEST_ALERT_ALLTIME) == hc::ALERT_NONE);
    CHECK(d.decide(5e8, net, 1e9, 1e8, true, 100000, true, 2) == hc::ALERT_BEST_24H);
    CHECK(d.decide(6e8, net, 1e9, 5e8, true, 100000 + 60, true, 2) == hc::ALERT_NONE);         // rate limit
    CHECK(d.decide(7e8, net, 1e9, 6e8, true, 100000 + 901, true, 2) == hc::ALERT_BEST_24H);
    CHECK(d.decide(9e8, net, 1e9, 8e8, false, 200000, true, 2) == hc::ALERT_NONE);             // no clock
    CHECK(d.decide(0, net, 1e9, 8e8, true, 200000, true, 2) == hc::ALERT_NONE);
    // all-time best still alerts inside the 24 h rate limit window
    CHECK(d.decide(3e9, net, 1e9, 8e8, true, 100000 + 905, true, 2) == hc::ALERT_BEST_ALL);
}

static void testQuiet()
{
    const uint8_t all = 0x7f, wk = 0x3e; // Mon..Fri (bit = wday, 0 = Sunday)
    CHECK(!hc::quietActive(false, all, 23 * 60, 7 * 60, true, 1, 0));
    CHECK(!hc::quietActive(true, all, 23 * 60, 7 * 60, false, 1, 0));
    CHECK(hc::quietActive(true, all, 23 * 60, 7 * 60, true, 1, 23 * 60 + 30));
    CHECK(hc::quietActive(true, all, 23 * 60, 7 * 60, true, 2, 6 * 60 + 59));
    CHECK(!hc::quietActive(true, all, 23 * 60, 7 * 60, true, 2, 7 * 60));
    CHECK(!hc::quietActive(true, all, 23 * 60, 7 * 60, true, 2, 12 * 60));
    CHECK(hc::quietActive(true, wk, 9 * 60, 17 * 60, true, 3, 10 * 60));
    CHECK(!hc::quietActive(true, wk, 9 * 60, 17 * 60, true, 0, 10 * 60)); // Sunday
}

static void testHistory()
{
    hc::HistAcc acc;
    hc::HistSample s{}, done{};
    int flushed = 0;
    for (int i = 0; i < 60; i++) { // 10 minutes of 10 s samples, then one into the next bucket
        s.ts = 1764000000u + i * 10;
        s.total = (uint16_t) (5000 + (i % 2) * 100);
        s.pool[0] = 3000; s.pool[1] = 2000;
        s.asic = 600; s.vr = 450 + (i % 2) * 10;
        flushed += acc.add(s, 600, done);
    }
    // 1764000000 % 600 == 0 -> exactly one bucket, flushes at the 61st sample
    CHECK(flushed == 0);
    s.ts = 1764000600u;
    CHECK(acc.add(s, 600, done));
    CHECK(done.ts == 1764000000u && done.total == 5050 && done.pool[0] == 3000 && done.vr == 455);
    s.ts = 0;
    CHECK(!acc.add(s, 600, done)); // unsynced clock ignored

    hc::HistSample buf[5];
    hc::HistRing r;
    r.init(buf, 5);
    for (int i = 1; i <= 7; i++) { hc::HistSample x{}; x.ts = (uint32_t) i; r.push(x); }
    CHECK(r.count == 5 && r.at(0).ts == 3 && r.at(4).ts == 7);

    static hc::HourlyStore hs;
    hs.reset();
    CHECK(hs.valid() && hs.count == 0);
    CHECK(sizeof(hc::HourlyStore) == 12 + 14 * 168);
    hc::HourlyRec rec{};
    rec.total = 100;
    uint32_t h0 = 1764000000u - 1764000000u % 3600;
    CHECK(hs.push(h0 + 17, rec));         // rounded down to the hour
    CHECK(hs.lastHour == h0);
    CHECK(!hs.push(h0, rec));             // same hour ignored
    rec.total = 200;
    CHECK(hs.push(h0 + 3 * 3600, rec));   // 2 missing hours -> gap markers
    CHECK(hs.count == 4);
    CHECK(hs.at(0).total == 100 && hs.at(1).total == hc::HOURLY_GAP && hs.at(2).pool[5] == hc::HOURLY_GAP && hs.at(3).total == 200);
    CHECK(hs.tsAt(0) == h0 && hs.tsAt(3) == h0 + 3 * 3600);
    for (int i = 0; i < 200; i++) { rec.total = (uint16_t) i; hs.push(h0 + (4 + i) * 3600, rec); }
    CHECK(hs.count == hc::HOURLY_N && hs.at(hc::HOURLY_N - 1).total == 199 && hs.tsAt(hc::HOURLY_N - 1) == h0 + 203 * 3600);
    CHECK(hs.valid());
    CHECK(hs.push(h0 + 1000 * 3600, rec) && hs.count == 1); // more than 7 days off -> restart
    CHECK(hc::histStride(360, 360) == 1 && hc::histStride(361, 360) == 2 && hc::histStride(8640, 360) == 24 && hc::histStride(1008, 400) == 3);
}

static void testOdds()
{
    // 6 TH/s vs 150 T: expected blocks/day = 6e12 * 86400 / (1.5e14 * 2^32)
    double lam = 6e12 * 86400 / (1.5e14 * 4294967296.0);
    double p = hc::blockChance(6e12, 1.5e14, 86400);
    CHECK(fabs(p - (1 - exp(-lam))) < 1e-12);
    double y = hc::blockChance(6e12, 1.5e14, 365.25 * 86400);
    CHECK(y > p * 300 && y < p * 366);
    printf("  odds 6 TH/s @150T: 1 in %.0f per day, %.4f%% per year\n", 1 / p, y * 100);
    CHECK(hc::blockChance(0, 1.5e14, 86400) == 0 && hc::blockChance(6e12, 0, 86400) == 0);
    CHECK(fabs(hc::blockChance(1e30, 1.0, 1.0) - 1.0) < 1e-12);
}

int main()
{
    testCoinbase();
    testMigration();
    testAlerts();
    testQuiet();
    testHistory();
    testOdds();
    printf("beta5: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
