// hcukOS v2.0.0-alpha.3 - raw-flash A/B store for the settings document (pure C++, host-testable)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Why: the whole settings document is ONE NVS blob ("json_cfg") and the NVS partition is only 24 KB
// (5 usable pages) shared with Wi-Fi calibration, best shares, chart history ... A blob rewrite needs the old and the
// new copy at the same time, so the real limit for the document is ~5.5 KB. Six pools + six backups + schedules
// pass that, and "could not write settings to flash (NVS may be full)" is the result.
// The partition table cannot grow without wiping settings, so the document now lives in two 32 KB slots of unused
// flash (0xFCC000 / 0xFD4000, same raw-address technique as the long history). NVS keeps a small copy of the
// non-hcukOS keys (Wi-Fi, stock pools ...) and a token that ties the raw store to this NVS (a "wipe settings"
// flash clears the NVS, so the raw store is ignored and settings really reset).
#pragma once

#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include "hc_flashmap.h"

namespace hc {

static const uint32_t CFG_FLASH_A = HC_CFG_A_BASE;
static const uint32_t CFG_FLASH_B = HC_CFG_B_BASE;
static const uint32_t CFG_SLOT_SIZE = HC_CFG_A_SIZE;
static const uint32_t CFG_FLASH_END = HC_CFG_B_BASE + HC_CFG_B_SIZE;
static const uint32_t CFG_MAGIC = 0x31474648; // "HFG1"
static const uint32_t CFG_SECTOR = 0x1000;

struct CfgHdr {
    uint32_t magic;
    uint32_t seq;
    uint32_t len;
    uint32_t crc;
    uint32_t token;
    uint32_t rsv[3];
};
static_assert(sizeof(CfgHdr) == 32, "CfgHdr is 32 bytes");
static const uint32_t CFG_MAX_PAYLOAD = CFG_SLOT_SIZE - sizeof(CfgHdr);

inline uint32_t cfgCrcUpdate(uint32_t crc, const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *) data;
    crc = ~crc;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

// keys that stay in NVS (everything not owned by hcukOS: Wi-Fi, stock pools 1/2, fan, ...)
inline bool cfgSlimKeep(const char *key) { return key && strncmp(key, "hc_", 3) != 0; }

// what to do at boot
enum CfgBoot : uint8_t {
    CB_FRESH = 0,        // nothing stored: defaults
    CB_USE_RAW,          // raw store valid and bound to this NVS
    CB_USE_NVS_MIGRATE,  // settings only in the NVS document (alpha.2 and older, or raw store missing/foreign): load it, then move to raw
};
inline CfgBoot cfgBootPlan(bool rawValid, uint32_t rawToken, bool nvsTokenSet, uint32_t nvsToken, bool nvsHasDoc)
{
    if (rawValid && nvsTokenSet && rawToken == nvsToken) return CB_USE_RAW;
    if (nvsHasDoc) return CB_USE_NVS_MIGRATE;
    return CB_FRESH; // NVS wiped (or never used): a leftover raw store belongs to an older install and is ignored
}

struct FlashIf {
    virtual bool read(uint32_t addr, void *dst, size_t n) = 0;
    virtual bool erase(uint32_t addr, size_t n) = 0;                 // sector aligned
    virtual bool write(uint32_t addr, const void *src, size_t n) = 0;
    virtual ~FlashIf() {}
};

class CfgStore {
public:
    explicit CfgStore(FlashIf &f) : m_f(f) {}

    uint32_t seq() const { return m_seq; }
    int activeSlot() const { return m_active; }      // -1 = none
    uint32_t activeLen() const { return m_len; }
    uint32_t token() const { return m_token; }

    // Finds the newest valid slot. Returns its payload length (>= 0) or -1 when none is valid.
    // buf may be null (header scan only); a payload longer than cap fails.
    long load(char *buf, size_t cap)
    {
        noteLoaded();
        CfgHdr h[2];
        bool ok[2] = {false, false};
        const uint32_t base[2] = {CFG_FLASH_A, CFG_FLASH_B};
        for (int i = 0; i < 2; i++) ok[i] = readHdr(base[i], h[i]);
        int pick = -1;
        for (int i = 0; i < 2; i++)
            if (ok[i] && (pick < 0 || (int32_t) (h[i].seq - h[pick].seq) > 0)) pick = i;
        if (pick < 0) { m_active = -1; return -1; }
        if (buf) {
            if (h[pick].len >= cap) { m_active = -1; return -1; }
            if (!m_f.read(base[pick] + sizeof(CfgHdr), buf, h[pick].len)) { m_active = -1; return -1; }
            buf[h[pick].len] = 0;
        }
        m_active = pick; m_seq = h[pick].seq; m_len = h[pick].len; m_token = h[pick].token;
        return (long) h[pick].len;
    }

    // Writes into the slot that does NOT hold the current document; the header goes last, so a power cut leaves
    // the previous slot as the newest valid one. Verified by reading back.
    bool save(const char *data, size_t len, uint32_t token)
    {
        if (len > CFG_MAX_PAYLOAD) return false;
        int target = m_active == 0 ? 1 : 0;
        uint32_t base = target ? CFG_FLASH_B : CFG_FLASH_A;
        size_t total = sizeof(CfgHdr) + len;
        size_t eraseLen = (total + CFG_SECTOR - 1) / CFG_SECTOR * CFG_SECTOR;
        CfgHdr h;
        memset(&h, 0xff, sizeof(h));
        h.magic = CFG_MAGIC;
        h.seq = m_seq + 1;
        h.len = (uint32_t) len;
        h.crc = cfgCrcUpdate(0, data, len);
        h.token = token;
        h.rsv[0] = h.rsv[1] = h.rsv[2] = 0;
        // the old content of the target slot may be longer: erase it entirely before the new header exists
        if (m_slotUsed[target] > eraseLen) eraseLen = m_slotUsed[target];
        if (eraseLen > CFG_SLOT_SIZE) eraseLen = CFG_SLOT_SIZE;
        if (!m_f.erase(base, eraseLen)) return false;
        if (len && !m_f.write(base + sizeof(CfgHdr), data, len)) return false;
        if (!m_f.write(base, &h, sizeof(h))) return false;
        CfgHdr r;
        if (!readHdr(base, r) || r.seq != h.seq || r.crc != h.crc || r.token != token) return false;
        m_slotUsed[target] = (uint32_t) ((total + CFG_SECTOR - 1) / CFG_SECTOR * CFG_SECTOR);
        m_active = target; m_seq = h.seq; m_len = (uint32_t) len; m_token = token;
        return true;
    }

    // remember how much of each slot was used (erase size next time); set by load()
    void noteLoaded()
    {
        const uint32_t base[2] = {CFG_FLASH_A, CFG_FLASH_B};
        for (int i = 0; i < 2; i++) {
            CfgHdr h;
            m_slotUsed[i] = readHdr(base[i], h) ? (uint32_t) ((sizeof(CfgHdr) + h.len + CFG_SECTOR - 1) / CFG_SECTOR * CFG_SECTOR) : CFG_SLOT_SIZE;
        }
    }

private:
    FlashIf &m_f;
    uint32_t m_seq = 0, m_len = 0, m_token = 0;
    int m_active = -1;
    uint32_t m_slotUsed[2] = {CFG_SLOT_SIZE, CFG_SLOT_SIZE}; // unknown content: erase all of it

    bool readHdr(uint32_t base, CfgHdr &h)
    {
        if (!m_f.read(base, &h, sizeof(h))) return false;
        if (h.magic != CFG_MAGIC || h.len > CFG_MAX_PAYLOAD) return false;
        uint32_t crc = 0;
        uint8_t tmp[256];
        for (uint32_t off = 0; off < h.len;) {
            size_t n = h.len - off < sizeof(tmp) ? h.len - off : sizeof(tmp);
            if (!m_f.read(base + sizeof(h) + off, tmp, n)) return false;
            crc = cfgCrcUpdate(crc, tmp, n);
            off += (uint32_t) n;
        }
        return crc == h.crc;
    }
};

} // namespace hc
