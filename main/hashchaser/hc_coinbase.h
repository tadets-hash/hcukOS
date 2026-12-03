// hcukOS beta5 - block template decoder for the dashboard "Block template" card.
// Decodes the coinbase transaction of a stratum mining.notify (coinb1 + extranonce1 + extranonce2 +
// coinb2) without building it: the extranonce bytes are read as zeros, which is fine because they
// are inside the scriptSig and only the parts around them are shown.
// Pure C++ (no ESP-IDF), host unit-tested in test/hcukos/test_hc_beta5.cpp.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace hc {

static const int TPL_SPK_MAX = 40;
static const int TPL_OPRET_MAX = 80;
static const int TPL_TAG_LEN = 64;

struct TplInfo {
    bool ok = false;
    uint32_t height = 0;
    uint64_t totalSat = 0;      // sum of all outputs = block subsidy + fees of the template
    int nOut = 0;
    bool segwitMarker = false;  // coinbase sent in witness serialization (unusual for stratum)
    char tag[TPL_TAG_LEN] = {0}; // printable text of the scriptSig after the height ("/solohash/")
    // payout = the largest non-OP_RETURN output
    int payoutIdx = -1;
    uint64_t payoutSat = 0;
    uint8_t payoutSpk[TPL_SPK_MAX] = {0};
    int payoutSpkLen = 0;       // full script length (bytes copied: min(len, TPL_SPK_MAX))
    int nPayoutLike = 0;        // outputs that are not OP_RETURN
    // first OP_RETURN output
    int nOpReturn = 0;
    bool witnessCommit = false; // beta6: some OP_RETURN output is the segwit commitment (6a 24 aa21a9ed ...)
    uint64_t opSat = 0;
    uint8_t opData[TPL_OPRET_MAX] = {0}; // pushed data (without OP_RETURN / push opcode)
    int opLen = 0;                       // bytes in opData
    int opScriptLen = 0;
};

// reader over coinb1 || zeros(en1Len + en2Len) || coinb2, all hex
struct CbReader {
    const char *h1;
    const char *h2;
    int l1, gap, l2;
    int pos = 0;
    bool err = false;

    static int nib(char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }
    static int hexByte(const char *h, int i)
    {
        int a = nib(h[2 * i]), b = nib(h[2 * i + 1]);
        return (a < 0 || b < 0) ? -1 : (a << 4) | b;
    }
    int size() const { return l1 + gap + l2; }
    int left() const { return size() - pos; }
    int byteAt(int i) const
    {
        if (i < l1) return hexByte(h1, i);
        if (i < l1 + gap) return 0;
        return hexByte(h2, i - l1 - gap);
    }
    uint8_t u8()
    {
        if (pos >= size()) { err = true; return 0; }
        int v = byteAt(pos++);
        if (v < 0) { err = true; return 0; }
        return (uint8_t) v;
    }
    uint64_t le(int n)
    {
        uint64_t v = 0;
        for (int i = 0; i < n; i++) v |= (uint64_t) u8() << (8 * i);
        return v;
    }
    uint64_t varint()
    {
        uint8_t f = u8();
        if (f < 0xfd) return f;
        if (f == 0xfd) return le(2);
        if (f == 0xfe) return le(4);
        return le(8);
    }
    void skip(uint64_t n)
    {
        if (n > (uint64_t) left()) { err = true; pos = size(); return; }
        pos += (int) n;
    }
};

inline bool isTagChar(int c) { return c >= 0x20 && c < 0x7f; }

// printable runs (>= 5 characters: shorter ones are mostly random bytes / merge-mining data) of scriptSig bytes [from, to), joined by a space
inline void extractTag(const CbReader &r, int from, int to, char *out, int outLen)
{
    int o = 0;
    out[0] = 0;
    int i = from;
    while (i < to && o < outLen - 1) {
        int j = i;
        while (j < to && isTagChar(r.byteAt(j))) j++;
        if (j - i >= 5) {
            if (o > 0 && o < outLen - 1) out[o++] = ' ';
            for (int k = i; k < j && o < outLen - 1; k++) out[o++] = (char) r.byteAt(k);
        }
        i = j + 1;
    }
    // trim
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = 0;
}

inline bool decodeTemplate(const char *cb1, const char *cb2, int en1Len, int en2Len, TplInfo &out)
{
    out = TplInfo();
    if (!cb1 || !cb2 || en1Len < 0 || en2Len < 0) return false;
    size_t s1 = strlen(cb1), s2 = strlen(cb2);
    if ((s1 & 1) || (s2 & 1) || s1 < 2 * 42) return false;
    CbReader r{cb1, cb2, (int) (s1 / 2), en1Len + en2Len, (int) (s2 / 2)};

    r.le(4); // version
    // optional witness marker + flag
    if (r.byteAt(r.pos) == 0x00 && r.byteAt(r.pos + 1) == 0x01) {
        out.segwitMarker = true;
        r.skip(2);
    }
    uint64_t nIn = r.varint();
    if (r.err || nIn != 1) return false;
    r.skip(32 + 4); // prevout (null hash, 0xffffffff)
    uint64_t sigLen = r.varint();
    if (r.err || sigLen > 100 + 64 || sigLen > (uint64_t) r.left()) return false;
    int sigStart = r.pos, sigEnd = r.pos + (int) sigLen;

    // BIP34 height: first push of the scriptSig
    int op = r.byteAt(sigStart);
    int tagFrom = sigStart;
    if (op >= 1 && op <= 8 && sigStart + 1 + op <= sigEnd) {
        uint32_t h = 0;
        for (int i = 0; i < op && i < 4; i++) h |= (uint32_t) r.byteAt(sigStart + 1 + i) << (8 * i);
        out.height = h;
        tagFrom = sigStart + 1 + op;
    } else if (op >= 0x51 && op <= 0x60) { // OP_1..OP_16 (tiny regtest heights)
        out.height = (uint32_t) (op - 0x50);
        tagFrom = sigStart + 1;
    }
    extractTag(r, tagFrom, sigEnd, out.tag, TPL_TAG_LEN);
    r.pos = sigEnd;
    r.le(4); // sequence
    uint64_t nOut = r.varint();
    if (r.err || nOut == 0 || nOut > 10000) return false;
    for (uint64_t i = 0; i < nOut; i++) {
        uint64_t sat = r.le(8);
        uint64_t spkLen = r.varint();
        if (r.err || spkLen > (uint64_t) r.left()) return false;
        int spk = r.pos;
        out.totalSat += sat;
        out.nOut++;
        if (spkLen >= 1 && r.byteAt(spk) == 0x6a) {
            if (spkLen >= 6 && r.byteAt(spk + 2) == 0xaa && r.byteAt(spk + 3) == 0x21 && r.byteAt(spk + 4) == 0xa9 &&
                r.byteAt(spk + 5) == 0xed)
                out.witnessCommit = true;
            if (out.nOpReturn++ == 0) {
                out.opSat = sat;
                out.opScriptLen = (int) spkLen;
                int p = spk + 1, end = spk + (int) spkLen;
                if (p < end) {
                    int pushOp = r.byteAt(p);
                    if (pushOp >= 1 && pushOp <= 0x4b) p++;
                    else if (pushOp == 0x4c && p + 1 < end) p += 2;
                    else if (pushOp == 0x4d && p + 2 < end) p += 3;
                }
                for (; p < end && out.opLen < TPL_OPRET_MAX; p++) out.opData[out.opLen++] = (uint8_t) r.byteAt(p);
            }
        } else {
            out.nPayoutLike++;
            if (out.payoutIdx < 0 || sat > out.payoutSat) {
                out.payoutIdx = (int) i;
                out.payoutSat = sat;
                out.payoutSpkLen = (int) spkLen;
                for (int k = 0; k < (int) spkLen && k < TPL_SPK_MAX; k++) out.payoutSpk[k] = (uint8_t) r.byteAt(spk + k);
            }
        }
        r.skip(spkLen);
    }
    if (r.err) return false;
    // witness section (only with the marker) and nLockTime are not needed
    out.ok = true;
    return true;
}

// script type of a payout output
enum SpkType { SPK_UNKNOWN = 0, SPK_P2PKH, SPK_P2SH, SPK_P2WPKH, SPK_P2WSH, SPK_P2TR, SPK_P2PK };
inline int spkType(const uint8_t *s, int n)
{
    if (n == 25 && s[0] == 0x76 && s[1] == 0xa9 && s[2] == 0x14 && s[23] == 0x88 && s[24] == 0xac) return SPK_P2PKH;
    if (n == 23 && s[0] == 0xa9 && s[1] == 0x14 && s[22] == 0x87) return SPK_P2SH;
    if (n == 22 && s[0] == 0x00 && s[1] == 0x14) return SPK_P2WPKH;
    if (n == 34 && s[0] == 0x00 && s[1] == 0x20) return SPK_P2WSH;
    if (n == 34 && s[0] == 0x51 && s[1] == 0x20) return SPK_P2TR;
    if ((n == 35 && s[0] == 0x21 && s[34] == 0xac) || (n == 67 && s[0] == 0x41 && s[66] == 0xac)) return SPK_P2PK;
    return SPK_UNKNOWN;
}
inline const char *spkTypeName(int t)
{
    switch (t) {
    case SPK_P2PKH: return "p2pkh";
    case SPK_P2SH: return "p2sh";
    case SPK_P2WPKH: return "p2wpkh";
    case SPK_P2WSH: return "p2wsh";
    case SPK_P2TR: return "p2tr";
    case SPK_P2PK: return "p2pk";
    default: return "unknown";
    }
}

// short form of an address for the dashboard: first 8 + "..." + last 7 characters
inline void shortAddr(const char *a, char *out, size_t len)
{
    size_t n = strlen(a);
    if (n <= 18) { snprintf(out, len, "%.18s", a); return; }
    snprintf(out, len, "%.8s...%s", a, a + n - 7);
}

// OP_RETURN label: "witness commitment", printable text, or the first bytes as hex
inline void opReturnLabel(const uint8_t *d, int n, char *out, size_t len)
{
    if (n >= 4 && d[0] == 0xaa && d[1] == 0x21 && d[2] == 0xa9 && d[3] == 0xed) {
        // aa21a9ed + 32-byte commitment
        char hx[16];
        snprintf(hx, sizeof(hx), "%02x%02x%02x", n > 4 ? d[4] : 0, n > 5 ? d[5] : 0, n > 6 ? d[6] : 0);
        snprintf(out, len, "witness commitment aa21a9ed%s...", hx);
        return;
    }
    int printable = 0;
    for (int i = 0; i < n; i++) printable += isTagChar(d[i]);
    if (n > 0 && printable * 10 >= n * 8) {
        size_t o = 0;
        for (int i = 0; i < n && o + 1 < len; i++) out[o++] = isTagChar(d[i]) ? (char) d[i] : '.';
        out[o] = 0;
        return;
    }
    size_t o = 0;
    for (int i = 0; i < n && i < 12 && o + 3 < len; i++) o += (size_t) snprintf(out + o, len - o, "%02x", d[i]);
    if (n > 12 && o + 4 < len) snprintf(out + o, len - o, "...");
    else if (o < len) out[o] = 0;
}

} // namespace hc
