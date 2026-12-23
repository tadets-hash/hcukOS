// hcukOS v2.1.0-rc4 - Stratum V1 hex validation (cherry-picked from NerdOS 2.0.0 #206)
// Rejects odd-length and non-hex strings for coinbase1, coinbase2, extranonce1, prevhash, merkle_branch, etc.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace stratum_hex {

inline bool isHexChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

inline uint8_t hexNibble(char c)
{
    if (c >= '0' && c <= '9') return (uint8_t) (c - '0');
    if (c >= 'a' && c <= 'f') return (uint8_t) (c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (uint8_t) (c - 'A' + 10);
    return 0;
}

// Returns true iff s is non-null, contains only ASCII hex digits, has even length,
// and (unless allowEmpty is true) has length > 0.
inline bool isValidEvenHex(const char *s, bool allowEmpty = false)
{
    if (!s) return false;
    size_t n = 0;
    for (; s[n] != '\0'; ++n) {
        if (!isHexChar(s[n])) return false;
    }
    if (!allowEmpty && n == 0) return false;
    return (n & 1u) == 0;
}

// Returns true iff s is non-null, contains only ASCII hex digits, and has exact length expectedHexChars.
inline bool isValidFixedHex(const char *s, size_t expectedHexChars)
{
    if (!s) return false;
    for (size_t i = 0; i < expectedHexChars; ++i) {
        if (s[i] == '\0' || !isHexChar(s[i])) return false;
    }
    return s[expectedHexChars] == '\0';
}

// Strict hex2bin: returns number of bytes written, or 0 on odd-length / non-hex / overflow.
// For empty string, returns 0 (caller checks isValidEvenHex if empty is permitted).
inline size_t strictHex2Bin(const char *hex, uint8_t *bin, size_t bin_len)
{
    if (!hex || !bin) return 0;
    size_t out = 0;
    while (hex[0] != '\0') {
        if (hex[1] == '\0') return 0; // odd length -> reject
        if (!isHexChar(hex[0]) || !isHexChar(hex[1])) return 0; // non-hex -> reject
        if (out >= bin_len) return 0; // output buffer too small
        bin[out++] = (uint8_t) ((hexNibble(hex[0]) << 4) | hexNibble(hex[1]));
        hex += 2;
    }
    return out;
}

} // namespace stratum_hex
