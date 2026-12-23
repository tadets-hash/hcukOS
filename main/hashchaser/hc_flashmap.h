// hcukOS v2.1.0-rc4 - single source of truth for the 16 MB raw-flash map (no ESP deps, host-testable)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Partition table (partitions.csv):
//   ... otadata 0xF10000 (8 KB), coredump 0xF12000 (64 KB -> 0xF22000),
//   hc_media 0xF30000 (0x94000 -> 0xFC4000: 5 splash slots, home logo, web header logo),
//   hc_hist  0xFC4000 (0x8000  -> 0xFCC000: long history, two 16 KB A/B copies).
//
// Raw unpartitioned area 0xFCC000..0x1000000 (208 KB, 52 sectors) is never touched by app / www OTA:
//   0xFCC000  HC_CFG_A_BASE     0x8000  settings document, copy A (preserved across rc3 -> rc4 upgrades)
//   0xFD4000  HC_CFG_B_BASE     0x8000  settings document, copy B (preserved across rc3 -> rc4 upgrades)
//   0xFDC000  HC_SIDEBAR_BASE   0x8000  sidebar emblem (48 B header + up to 30,000 B payload)
//   0xFE4000  HC_BLKMETA_BASE   0x1000  per-block winning hash & status (one 4 KB sector)
//   0xFE5000..0x1000000         0x1B000 reserved for future hcukOS data (unused)
#pragma once

#include <stdint.h>

namespace hc {

static const uint32_t HC_FLASH_SIZE    = 0x1000000; // 16 MB
static const uint32_t HC_SECTOR        = 0x1000;    // 4 KB erase sector

// Partitioned hcukOS regions (partitions.csv)
static const uint32_t HC_MEDIA_BASE    = 0xF30000;
static const uint32_t HC_MEDIA_SIZE    = 0x94000;   // -> 0xFC4000
static const uint32_t HC_HIST_BASE     = 0xFC4000;
static const uint32_t HC_HIST_SIZE     = 0x8000;    // -> 0xFCC000

// Unpartitioned raw-flash regions
static const uint32_t HC_RAW_BEGIN     = 0xFCC000;
static const uint32_t HC_CFG_A_BASE    = 0xFCC000;
static const uint32_t HC_CFG_A_SIZE    = 0x8000;
static const uint32_t HC_CFG_B_BASE    = 0xFD4000;
static const uint32_t HC_CFG_B_SIZE    = 0x8000;
static const uint32_t HC_SIDEBAR_BASE  = 0xFDC000;
static const uint32_t HC_SIDEBAR_SIZE  = 0x8000;
static const uint32_t HC_BLKMETA_BASE  = 0xFE4000;
static const uint32_t HC_BLKMETA_SIZE  = 0x1000;
static const uint32_t HC_RESERVED_BASE = 0xFE5000;

// Legacy v2.1.0-rc3 overlapping addresses (read-only migration sources; NEVER erased/written by logo/blkmeta)
static const uint32_t HC_LEGACY_RC3_SIDEBAR_BASE = 0xFCC000;
static const uint32_t HC_LEGACY_RC3_BLKMETA_BASE = 0xFD4000;

constexpr bool hcNoOverlap(uint32_t a, uint32_t as, uint32_t b, uint32_t bs)
{
    return a + as <= b || b + bs <= a;
}

static_assert(HC_MEDIA_BASE + HC_MEDIA_SIZE == HC_HIST_BASE, "hc_media ends where hc_hist starts");
static_assert(HC_HIST_BASE + HC_HIST_SIZE == HC_RAW_BEGIN, "hc_hist ends where raw area starts");
static_assert(HC_CFG_A_BASE == HC_RAW_BEGIN, "CFG_A starts the raw area");
static_assert(HC_CFG_A_BASE + HC_CFG_A_SIZE == HC_CFG_B_BASE, "CFG_A/B contiguous");
static_assert(HC_CFG_B_BASE + HC_CFG_B_SIZE == HC_SIDEBAR_BASE, "SIDEBAR follows CFG_B");
static_assert(HC_SIDEBAR_BASE + HC_SIDEBAR_SIZE == HC_BLKMETA_BASE, "BLKMETA follows SIDEBAR");
static_assert(HC_BLKMETA_BASE + HC_BLKMETA_SIZE == HC_RESERVED_BASE, "RESERVED follows BLKMETA");

static_assert(hcNoOverlap(HC_MEDIA_BASE, HC_MEDIA_SIZE, HC_HIST_BASE, HC_HIST_SIZE), "media/hist overlap");
static_assert(hcNoOverlap(HC_HIST_BASE, HC_HIST_SIZE, HC_CFG_A_BASE, HC_CFG_A_SIZE), "hist/CFG_A overlap");
static_assert(hcNoOverlap(HC_CFG_A_BASE, HC_CFG_A_SIZE, HC_CFG_B_BASE, HC_CFG_B_SIZE), "CFG_A/CFG_B overlap");
static_assert(hcNoOverlap(HC_CFG_A_BASE, HC_CFG_A_SIZE, HC_SIDEBAR_BASE, HC_SIDEBAR_SIZE), "CFG_A/SIDEBAR overlap");
static_assert(hcNoOverlap(HC_CFG_A_BASE, HC_CFG_A_SIZE, HC_BLKMETA_BASE, HC_BLKMETA_SIZE), "CFG_A/BLKMETA overlap");
static_assert(hcNoOverlap(HC_CFG_B_BASE, HC_CFG_B_SIZE, HC_SIDEBAR_BASE, HC_SIDEBAR_SIZE), "CFG_B/SIDEBAR overlap");
static_assert(hcNoOverlap(HC_CFG_B_BASE, HC_CFG_B_SIZE, HC_BLKMETA_BASE, HC_BLKMETA_SIZE), "CFG_B/BLKMETA overlap");
static_assert(hcNoOverlap(HC_SIDEBAR_BASE, HC_SIDEBAR_SIZE, HC_BLKMETA_BASE, HC_BLKMETA_SIZE), "SIDEBAR/BLKMETA overlap");

static_assert((HC_MEDIA_BASE % HC_SECTOR) == 0 && (HC_HIST_BASE % HC_SECTOR) == 0 &&
              (HC_CFG_A_BASE % HC_SECTOR) == 0 && (HC_CFG_B_BASE % HC_SECTOR) == 0 &&
              (HC_SIDEBAR_BASE % HC_SECTOR) == 0 && (HC_BLKMETA_BASE % HC_SECTOR) == 0,
              "all raw flash regions must be 4 KB sector aligned");
static_assert((HC_CFG_A_SIZE % HC_SECTOR) == 0 && (HC_CFG_B_SIZE % HC_SECTOR) == 0 &&
              (HC_SIDEBAR_SIZE % HC_SECTOR) == 0 && (HC_BLKMETA_SIZE % HC_SECTOR) == 0,
              "all raw flash sizes must be multiples of 4 KB");
static_assert(HC_RESERVED_BASE <= HC_FLASH_SIZE &&
              HC_CFG_A_BASE + HC_CFG_A_SIZE <= HC_FLASH_SIZE &&
              HC_CFG_B_BASE + HC_CFG_B_SIZE <= HC_FLASH_SIZE &&
              HC_SIDEBAR_BASE + HC_SIDEBAR_SIZE <= HC_FLASH_SIZE &&
              HC_BLKMETA_BASE + HC_BLKMETA_SIZE <= HC_FLASH_SIZE,
              "all raw flash regions must fit within 16 MB flash");

} // namespace hc
