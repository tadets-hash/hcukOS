// hcukOS v2.0.0-alpha.3 host tests: settings document store (raw flash A/B), migration, power-cut safety, 6+6 pools
#include <stdio.h>
#include <string.h>
#include <vector>
#include <string>
#include "hc_cfgstore.h"
#include "hc_cfgdoc_gen.h"

static int g_ok = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_ok++; else { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
using namespace hc;

// flash window 0xFCC000 .. 0xFDC000 with NOR semantics (erase -> 0xFF, write can only clear bits), optional power cut
struct RamFlash : FlashIf {
    std::vector<uint8_t> m = std::vector<uint8_t>(CFG_FLASH_END - CFG_FLASH_A, 0xff);
    long cutAfter = -1; long ops = 0; bool dead = false;       // cut: this op and every later one fails (half-done)
    bool alive() { if (dead) return false; if (cutAfter >= 0 && ops++ >= cutAfter) { dead = true; return false; } return true; }
    bool read(uint32_t a, void *d, size_t n) override { if (a < CFG_FLASH_A || a + n > CFG_FLASH_END) return false; memcpy(d, &m[a - CFG_FLASH_A], n); return true; }
    bool erase(uint32_t a, size_t n) override {
        if (a % CFG_SECTOR || n % CFG_SECTOR || a < CFG_FLASH_A || a + n > CFG_FLASH_END) return false;
        if (!alive()) { memset(&m[a - CFG_FLASH_A], 0xff, (n / 2) / CFG_SECTOR * CFG_SECTOR); return false; }
        memset(&m[a - CFG_FLASH_A], 0xff, n); return true;
    }
    bool write(uint32_t a, const void *s, size_t n) override {
        if (a < CFG_FLASH_A || a + n > CFG_FLASH_END) return false;
        size_t k = n; bool ok = alive(); if (!ok) k = n / 2;     // power cut in the middle of a write
        for (size_t i = 0; i < k; i++) m[a - CFG_FLASH_A + i] &= ((const uint8_t *) s)[i];
        return ok;
    }
};

static std::string toJson(JsonDocument &d) { std::string s; serializeJson(d, s); return s; }
static std::string loadAll(RamFlash &f, long *len = nullptr)
{
    CfgStore st(f);
    long n = st.load(nullptr, 0);
    if (len) *len = n;
    if (n < 0) return "";
    std::vector<char> b(n + 1);
    CHECK(st.load(b.data(), b.size()) == n);
    return std::string(b.data(), n);
}

int main()
{
    // ---------------------------------------------------------------- 1. sizes: why NVS (24 KB, ~5.7 KB document) could not hold it
    JsonDocument real, mx;
    gen::build(real, false); gen::build(mx, true);
    size_t realB = measureJson(real), maxB = measureJson(mx);
    printf("document: realistic 6+6 = %zu bytes, every field at max length = %zu bytes (raw slot payload %u)\n", realB, maxB, (unsigned) CFG_MAX_PAYLOAD);
    CHECK(realB > 5750);                         // above what the 24 KB NVS can rewrite next to the other users (nvs model: 5750)
    CHECK(maxB <= CFG_MAX_PAYLOAD / 2);          // >= 50 % headroom even with every field at max length
    CHECK(realB <= CFG_MAX_PAYLOAD / 4);

    // ---------------------------------------------------------------- 2. save a full 6+6 config repeatedly, A/B alternate, every load identical
    {
        RamFlash f; CfgStore st(f); st.load(nullptr, 0);
        const uint32_t TOK = 0xC0FFEE01u;
        std::string last;
        for (int i = 0; i < 300; i++) {
            JsonDocument d; gen::build(d, i % 2 == 0, (unsigned) i);
            d["hc_s3_port"] = 3000 + i;                    // an edit
            last = toJson(d);
            CHECK(st.save(last.data(), last.size(), TOK));
            if (i % 37 == 0) {
                CHECK(loadAll(f) == last);
                CHECK(st.activeSlot() == (i % 2));         // alternates A, B, A ...
            }
        }
        CHECK(loadAll(f) == last);
        CfgStore fresh(f); CHECK(fresh.load(nullptr, 0) == (long) last.size() && fresh.token() == TOK && fresh.seq() == 300);
        // a document that does not fit is refused and the previous one stays valid
        std::string big(CFG_MAX_PAYLOAD + 1, 'x');
        CHECK(!st.save(big.data(), big.size(), TOK));
        CHECK(loadAll(f) == last);
    }

    // ---------------------------------------------------------------- 3. power cut at EVERY step of a save: old or new document, never garbage
    {
        JsonDocument d1, d2; gen::build(d1, false); gen::build(d2, true); d2["hc_s6_name"] = "AUR new";
        std::string a = toJson(d1), b = toJson(d2);
        int cuts = 0;
        for (long cut = 0; cut < 12; cut++) {
            RamFlash f; CfgStore st(f); st.load(nullptr, 0);
            CHECK(st.save(a.data(), a.size(), 7));
            f.cutAfter = cut; f.ops = 0;
            bool ok = st.save(b.data(), b.size(), 7);
            if (!ok) cuts++;
            f.cutAfter = -1; f.dead = false;
            std::string got = loadAll(f);
            CHECK(got == a || got == b);
            if (ok) CHECK(got == b);
        }
        CHECK(cuts >= 3);
        // flipped bit in the newest copy: the older valid copy is used
        RamFlash f; CfgStore st(f); st.load(nullptr, 0);
        st.save(a.data(), a.size(), 7); st.save(b.data(), b.size(), 7);
        uint32_t base = st.activeSlot() ? CFG_FLASH_B : CFG_FLASH_A;
        f.m[base - CFG_FLASH_A + sizeof(CfgHdr) + 100] ^= 0x10;
        CHECK(loadAll(f) == a);
    }

    // ---------------------------------------------------------------- 4. boot decision / migration / wipe
    CHECK(cfgBootPlan(true, 5, true, 5, true) == CB_USE_RAW);
    CHECK(cfgBootPlan(true, 5, true, 5, false) == CB_USE_RAW);          // small NVS copy lost, token kept
    CHECK(cfgBootPlan(false, 0, false, 0, true) == CB_USE_NVS_MIGRATE);  // alpha.2 -> alpha.3: settings only in NVS
    CHECK(cfgBootPlan(true, 5, false, 0, true) == CB_USE_NVS_MIGRATE);   // token missing: trust the NVS document
    CHECK(cfgBootPlan(true, 5, true, 9, true) == CB_USE_NVS_MIGRATE);    // foreign raw store
    CHECK(cfgBootPlan(true, 5, false, 0, false) == CB_FRESH);            // "wipe settings" flash: NVS empty -> old raw copy ignored
    CHECK(cfgBootPlan(false, 0, false, 0, false) == CB_FRESH);

    {   // migration keeps every key: alpha.2 NVS document -> raw store -> reload -> identical; NVS keeps only the non-hcukOS keys
        JsonDocument legacy; gen::build(legacy, false);
        std::string before = toJson(legacy);
        RamFlash f; CfgStore st(f); st.load(nullptr, 0);
        CHECK(st.save(before.data(), before.size(), 42));
        std::string after = loadAll(f);
        CHECK(after == before);
        JsonDocument re; CHECK(!deserializeJson(re, after));
        int total = 0, hcKeys = 0, same = 0;
        for (JsonPairConst kv : legacy.as<JsonObjectConst>()) {
            total++;
            if (!cfgSlimKeep(kv.key().c_str())) hcKeys++;
            std::string a1, a2; serializeJson(kv.value(), a1); serializeJson(re[kv.key()], a2);
            same += a1 == a2;
        }
        CHECK(total == (int) re.size() && same == total);
        // slim copy
        JsonDocument slim;
        for (JsonPairConst kv : legacy.as<JsonObjectConst>()) if (cfgSlimKeep(kv.key().c_str())) slim[kv.key()] = kv.value();
        std::string sl = toJson(slim);
        printf("migration: %d keys, %d hcukOS keys (raw only), NVS copy %zu bytes (was %zu)\n", total, hcKeys, sl.size(), before.size());
        CHECK(sl.size() < 2500 && sl.size() * 2 < before.size());
        CHECK(slim["hc_s3_url"].isNull() && slim["hc_b6_user"].isNull() && !slim["wifissid"].isNull() && !slim["stratumurl"].isNull());
    }

    printf("alpha3-cfg: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
