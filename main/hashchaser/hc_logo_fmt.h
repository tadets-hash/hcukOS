// hcukOS - on-flash layout and header for user logos (no ESP / LVGL deps; used by firmware and host tests)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "hc_flashmap.h"

namespace hc {

// 16 MB flash: after coredump (0xF12000, 64 KB -> 0xF22000) and the 5 splash slots
// (0xF30000 + 5 * 0x1B000 = 0xFB7000). Home logo then header logo. These addresses
// are also declared as the hc_media data partition in partitions.csv.
static const uint32_t LOGO_FLASH_BASE = 0xFB7000;
static const uint32_t LOGO_HOME_AREA = 0x5000;   // 5 sectors
static const uint32_t LOGO_HEADER_AREA = 0x8000; // 8 sectors
static const uint32_t LOGO_FLASH_END = LOGO_FLASH_BASE + LOGO_HOME_AREA + LOGO_HEADER_AREA; // 0xFC4000
// v2.1.0-rc4: sidebar emblem moved to dedicated non-overlapping sectors (0xFDC000..0xFE4000)
static const uint32_t LOGO_SIDEBAR_BASE = HC_SIDEBAR_BASE;
static const uint32_t LOGO_SIDEBAR_AREA = HC_SIDEBAR_SIZE;
static const uint32_t LOGO_SECTOR = 0x1000;
static const uint32_t LOGO_HDR_SIZE = 48;
static const uint32_t LOGO_MAGIC = 0x474C4348; // 'HCLG'

struct LogoHdr {
    uint32_t magic;
    uint32_t version;
    uint32_t kind;
    uint32_t len;
    uint32_t crc;
    char mime[16];
    uint32_t reserved[3];
};
static_assert(sizeof(LogoHdr) == 48, "logo header size");

inline uint32_t logoAreaBase(int kind) // kind 0 = home, 1 = header, 2 = sidebar
{
    if (kind == 0) return LOGO_FLASH_BASE;
    if (kind == 2) return LOGO_SIDEBAR_BASE;
    return LOGO_FLASH_BASE + LOGO_HOME_AREA;
}
inline uint32_t logoAreaSize(int kind) { return kind == 0 ? LOGO_HOME_AREA : (kind == 2 ? LOGO_SIDEBAR_AREA : LOGO_HEADER_AREA); }

// In-memory model of "erase + write payload + write header last + read-back CRC".
// Used by logoSave on the device and by the host test (fake flash).
// flash[] is one logo area (already the right size). Returns 0 on success, or a
// negative code: -1 bad arg, -2 erase, -3 write, -4 verify.
template <typename Erase, typename Write, typename Read>
int logoCommitAndVerify(uint8_t *bounce, size_t bounceLen, const uint8_t *data, size_t len, int kind,
                        const char *mime, uint32_t (*crc32)(uint32_t, const uint8_t *, size_t),
                        Erase erase, Write write, Read read)
{
    if (!bounce || bounceLen < LOGO_HDR_SIZE || !data || !crc32) return -1;
    if (kind != 0 && kind != 1 && kind != 2) return -1;
    const uint32_t area = logoAreaSize(kind);
    if (len == 0 || LOGO_HDR_SIZE + len > area) return -1;
    if (!erase(0, area)) return -2;

    uint32_t crc = 0;
    for (size_t off = 0; off < len; off += bounceLen) {
        size_t n = len - off < bounceLen ? len - off : bounceLen;
        for (size_t i = 0; i < n; i++) bounce[i] = data[off + i];
        crc = crc32(crc, bounce, n);
        if (!write(LOGO_HDR_SIZE + (uint32_t) off, bounce, n)) return -3;
    }

    LogoHdr h;
    for (size_t i = 0; i < sizeof(h); i++) ((uint8_t *) &h)[i] = 0xff;
    h.magic = LOGO_MAGIC;
    h.version = 1;
    h.kind = (uint32_t) kind;
    h.len = (uint32_t) len;
    h.crc = crc;
    for (size_t i = 0; i < sizeof(h.mime); i++) h.mime[i] = 0;
    if (mime) {
        size_t i = 0;
        for (; mime[i] && i + 1 < sizeof(h.mime); i++) h.mime[i] = mime[i];
        h.mime[i] = 0;
    }
    for (size_t i = 0; i < sizeof(h); i++) bounce[i] = ((uint8_t *) &h)[i];
    if (!write(0, bounce, sizeof(h))) return -3;

    uint32_t c = 0;
    for (size_t off = 0; off < len; off += bounceLen) {
        size_t n = len - off < bounceLen ? len - off : bounceLen;
        if (!read(LOGO_HDR_SIZE + (uint32_t) off, bounce, n)) return -4;
        c = crc32(c, bounce, n);
    }
    if (c != crc) return -4;
    LogoHdr rh;
    if (!read(0, bounce, sizeof(rh))) return -4;
    for (size_t i = 0; i < sizeof(rh); i++) ((uint8_t *) &rh)[i] = bounce[i];
    if (rh.magic != LOGO_MAGIC || rh.version != 1 || rh.kind != (uint32_t) kind || rh.len != len || rh.crc != crc)
        return -4;
    return 0;
}

// What the Home-screen logo box should show. A custom home logo always wins;
// splash thumbs only fill the box when there is no custom logo and logo-tile is on.
inline const void *logoBoxSource(const void *custom, const void *thumb, const void *brand, bool logoTile, int nImg)
{
    if (custom) return custom;
    if (logoTile && nImg > 0 && thumb) return thumb;
    return brand;
}

} // namespace hc
