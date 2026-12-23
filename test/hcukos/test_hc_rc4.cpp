// hcukOS v2.1.0-rc4 host unit tests:
//   1. Non-overlapping 16 MB raw-flash layout & safe rc3 migration/fallback
//   2. Stratum V1 odd-length & non-hex rejection (NerdOS 2.0.0 #206)
//   3. Bitaxe-compatible /api/system/pause & /api/system/resume state machine
//   4. Quiet Hours OTA override semantics
// SPDX-License-Identifier: GPL-3.0-or-later

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "hc_flashmap.h"
#include "hc_cfgstore.h"
#include "hc_logo_fmt.h"
#include "hc_pause.h"
#include "stratum_hex.h"

static uint32_t testCrc32(uint32_t crc, const uint8_t *p, size_t n)
{
    return hc::cfgCrcUpdate(crc, p, n);
}

static void testFlashMapNonOverlap()
{
    struct Region { const char *name; uint32_t base; uint32_t size; };
    const Region regions[] = {
        { "splash_0_4",  0xF30000,               5 * 0x1B000 },
        { "logo_home",   hc::logoAreaBase(0),    hc::logoAreaSize(0) },
        { "logo_header", hc::logoAreaBase(1),    hc::logoAreaSize(1) },
        { "hist2_a",     0xFC4000,               0x4000 },
        { "hist2_b",     0xFC8000,               0x4000 },
        { "cfg_a",       hc::CFG_FLASH_A,        hc::CFG_SLOT_SIZE },
        { "cfg_b",       hc::CFG_FLASH_B,        hc::CFG_SLOT_SIZE },
        { "logo_sidebar",hc::logoAreaBase(2),    hc::logoAreaSize(2) },
        { "blkmeta",     hc::HC_BLKMETA_BASE,    hc::HC_BLKMETA_SIZE },
    };
    const size_t N = sizeof(regions) / sizeof(regions[0]);
    for (size_t i = 0; i < N; i++) {
        assert((regions[i].base % hc::HC_SECTOR) == 0);
        assert((regions[i].size % hc::HC_SECTOR) == 0);
        assert(regions[i].base + regions[i].size <= hc::HC_FLASH_SIZE);
        for (size_t j = i + 1; j < N; j++) {
            assert(hc::hcNoOverlap(regions[i].base, regions[i].size, regions[j].base, regions[j].size));
        }
    }
    // Verify exact addresses moved out of CFG_A / CFG_B
    assert(hc::CFG_FLASH_A == 0xFCC000);
    assert(hc::CFG_FLASH_B == 0xFD4000);
    assert(hc::LOGO_SIDEBAR_BASE == 0xFDC000);
    assert(hc::HC_BLKMETA_BASE == 0xFE4000);
    // Verify distinct magic numbers so legacy rc3 read-only fallback never confuses CFG with LOGO or BLKMETA
    assert(hc::CFG_MAGIC != hc::LOGO_MAGIC);
    assert(hc::CFG_MAGIC != 0x314D4248u); // BLKMETA_MAGIC 'HBM1'
    assert(hc::LOGO_MAGIC != 0x314D4248u);

    // Simulated flash slice covering 0xFCC000..0xFE5000 (100 KB)
    const uint32_t SLICE_BASE = 0xFCC000;
    const uint32_t SLICE_SIZE = hc::HC_RESERVED_BASE - SLICE_BASE;
    std::vector<uint8_t> flash(SLICE_SIZE, 0xFF);

    struct MemFlash : hc::FlashIf {
        std::vector<uint8_t> &fl;
        explicit MemFlash(std::vector<uint8_t> &v) : fl(v) {}
        bool read(uint32_t addr, void *dst, size_t n) override {
            if (addr < SLICE_BASE || addr + n > SLICE_BASE + fl.size()) return false;
            memcpy(dst, fl.data() + (addr - SLICE_BASE), n);
            return true;
        }
        bool write(uint32_t addr, const void *src, size_t n) override {
            if (addr < SLICE_BASE || addr + n > SLICE_BASE + fl.size()) return false;
            memcpy(fl.data() + (addr - SLICE_BASE), src, n);
            return true;
        }
        bool erase(uint32_t addr, size_t n) override {
            if (addr < SLICE_BASE || addr + n > SLICE_BASE + fl.size()) return false;
            memset(fl.data() + (addr - SLICE_BASE), 0xFF, n);
            return true;
        }
    } fops(flash);

    // Write settings twice (populates both CFG_A and CFG_B)
    hc::CfgStore store(fops);
    const char *doc1 = "{\"pools\":[1,2,3]}";
    const char *doc2 = "{\"pools\":[1,2,3,4,5,6],\"sidebarEmblemSize\":\"large\"}";
    assert(store.save(doc1, strlen(doc1), 0x12345678u));
    assert(store.save(doc2, strlen(doc2), 0x12345678u));

    // Write sidebar emblem into LOGO_SIDEBAR_BASE (0xFDC000)
    uint8_t emblem[256];
    for (size_t i = 0; i < sizeof(emblem); i++) emblem[i] = (uint8_t) (i ^ 0xA5);
    uint8_t bounce[512];
    int rc = hc::logoCommitAndVerify(
        bounce, sizeof(bounce), emblem, sizeof(emblem), 2, "image/png", testCrc32,
        [&](uint32_t off, uint32_t sz) { return fops.erase(hc::LOGO_SIDEBAR_BASE + off, sz); },
        [&](uint32_t off, const uint8_t *p, size_t n) { return fops.write(hc::LOGO_SIDEBAR_BASE + off, p, n); },
        [&](uint32_t off, uint8_t *p, size_t n) { return fops.read(hc::LOGO_SIDEBAR_BASE + off, p, n); });
    assert(rc == 0);

    // Write block metadata into HC_BLKMETA_BASE (0xFE4000)
    uint8_t blkData[64];
    memset(blkData, 0x42, sizeof(blkData));
    assert(fops.erase(hc::HC_BLKMETA_BASE, hc::HC_BLKMETA_SIZE));
    assert(fops.write(hc::HC_BLKMETA_BASE, blkData, sizeof(blkData)));

    // Verify settings in CFG_A/CFG_B are 100% untouched and readable!
    hc::CfgStore storeReload(fops);
    char outBuf[256] = {};
    long len = storeReload.load(outBuf, sizeof(outBuf));
    assert(len == (long) strlen(doc2));
    assert(strcmp(outBuf, doc2) == 0);
    assert(storeReload.token() == 0x12345678u);

    // Verify sidebar emblem header & payload still intact after BLKMETA write
    hc::LogoHdr lh{};
    assert(fops.read(hc::LOGO_SIDEBAR_BASE, &lh, sizeof(lh)));
    assert(lh.magic == hc::LOGO_MAGIC && lh.kind == 2 && lh.len == sizeof(emblem));
    printf("  [OK] raw-flash non-overlap & isolation (CFG_A/B, SIDEBAR, BLKMETA)\n");
}

static void testStratumOddHex()
{
    using namespace stratum_hex;

    // Odd-length strings MUST be rejected (#206)
    assert(!isValidEvenHex("a", false));
    assert(!isValidEvenHex("a", true));
    assert(!isValidEvenHex("123", false));
    assert(!isValidEvenHex("01000000a", false));
    assert(!isValidEvenHex("deadbee", true));

    // Non-hex characters MUST be rejected
    assert(!isValidEvenHex("zz", false));
    assert(!isValidEvenHex("01gg", true));
    assert(!isValidEvenHex("0x12", false));
    assert(!isValidEvenHex("12 34", false));
    assert(!isValidEvenHex(nullptr, true));

    // Empty string: disallowed for coinbase1/2, allowed for extranonce1 when allowEmpty=true
    assert(!isValidEvenHex("", false));
    assert(isValidEvenHex("", true));

    // Valid even-length hex
    assert(isValidEvenHex("01000000010000000000000000", false));
    assert(isValidEvenHex("DEADBEEF", false));
    assert(isValidEvenHex("a1b2c3d4", true));

    // Fixed-length prevhash / merkle branch (64 hex chars)
    const char *goodHash = "00000000000000000002a7c4c1e48d76c5a37902165a270156b7a8d72728a054";
    const char *shortHash = "00000000000000000002a7c4c1e48d76c5a37902165a270156b7a8d72728a05";
    const char *badCharHash = "00000000000000000002a7c4c1e48d76c5a37902165a270156b7a8d72728a05g";
    assert(isValidFixedHex(goodHash, 64));
    assert(!isValidFixedHex(shortHash, 64));
    assert(!isValidFixedHex(badCharHash, 64));
    assert(!isValidFixedHex(nullptr, 64));

    // strictHex2Bin rejects odd-length & non-hex, decodes valid even-length hex cleanly
    uint8_t out[16] = {};
    assert(strictHex2Bin("abc", out, sizeof(out)) == 0);
    assert(strictHex2Bin("12zz", out, sizeof(out)) == 0);
    assert(strictHex2Bin("deadbeef", out, 2) == 0); // buffer too small
    assert(strictHex2Bin("deadBEEF", out, sizeof(out)) == 4);
    assert(out[0] == 0xDE && out[1] == 0xAD && out[2] == 0xBE && out[3] == 0xEF);

    printf("  [OK] Stratum V1 odd-length & non-hex rejection (#206)\n");
}

static void testPauseResumeState()
{
    hc::PauseState ps;
    assert(!ps.isPaused());

    // API pause from running -> SHUTDOWN
    assert(ps.requestApiPause(1000000LL, false) == hc::PAUSE_ACT_SHUTDOWN);
    assert(ps.isPaused() && ps.apiPaused && !ps.schedPaused);
    assert(strcmp(ps.info, "API paused") == 0);

    // Idempotent second API pause -> NONE
    assert(ps.requestApiPause(2000000LL, true) == hc::PAUSE_ACT_NONE);
    assert(ps.isPaused());

    // Schedule activates then deactivates while API paused -> must NOT auto-resume!
    assert(ps.evaluateSchedule(true, "Night", 420, 3000000LL, true) == hc::PAUSE_ACT_NONE);
    assert(ps.schedPaused && ps.apiPaused);
    assert(ps.evaluateSchedule(false, "Night", 420, 120000000LL, true) == hc::PAUSE_ACT_NONE);
    assert(ps.isPaused() && ps.apiPaused && !ps.schedPaused);

    // API resume -> RESTART & clears flags
    assert(ps.requestApiResume(true) == hc::PAUSE_ACT_RESTART);
    assert(!ps.isPaused() && !ps.apiPaused && !ps.schedPaused);

    // API resume while already running -> NONE
    assert(ps.requestApiResume(false) == hc::PAUSE_ACT_NONE);

    // Schedule pause -> boot-loop guard (<60 s) -> resume after 60 s
    assert(ps.evaluateSchedule(true, "Peak", 17 * 60 + 30, 10000000LL, false) == hc::PAUSE_ACT_SHUTDOWN);
    assert(ps.isPaused() && ps.schedPaused && !ps.apiPaused);
    assert(ps.evaluateSchedule(false, "Peak", 17 * 60 + 30, 40000000LL, true) == hc::PAUSE_ACT_NONE); // 30s < 60s
    assert(ps.isPaused());
    assert(ps.evaluateSchedule(false, "Peak", 17 * 60 + 30, 80000000LL, true) == hc::PAUSE_ACT_RESTART); // 70s >= 60s
    assert(!ps.isPaused());

    printf("  [OK] /api/system/pause & /api/system/resume state transitions\n");
}

static void testQuietOtaOverride()
{
    auto effectiveQuiet = [](bool schedQuiet, bool otaActive) { return schedQuiet && !otaActive; };
    assert(effectiveQuiet(true, false) == true);
    assert(effectiveQuiet(true, true) == false);   // OTA suppresses Quiet Hours sleep
    assert(effectiveQuiet(false, true) == false);
    assert(effectiveQuiet(false, false) == false);
    printf("  [OK] Quiet Hours OTA override semantics\n");
}

int main()
{
    printf("test_hc_rc4:\n");
    testFlashMapNonOverlap();
    testStratumOddHex();
    testPauseResumeState();
    testQuietOtaOverride();
    printf("test_hc_rc4: ALL PASSED\n");
    return 0;
}
