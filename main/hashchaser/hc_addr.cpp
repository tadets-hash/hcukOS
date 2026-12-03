// hcukOS beta5 - scriptPubKey -> address, using the segwit / base58 code of the coinbase_decoder
// component (b58_sha256_impl must be set before base58 addresses are encoded).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_addr.h"
#include <string.h>
#include "hc_coinbase.h"

extern "C" {
#include "segwit_addr.h"
#include "libbase58.h"
}

namespace hc {

bool spkToAddress(const uint8_t *s, int n, char *out, size_t len)
{
    if (!out || len < 2) return false;
    out[0] = 0;
    char buf[100];
    bool ok = false;
    switch (spkType(s, n)) {
    case SPK_P2WPKH: ok = segwit_addr_encode(buf, "bc", 0, s + 2, 20) == 1; break;
    case SPK_P2WSH: ok = segwit_addr_encode(buf, "bc", 0, s + 2, 32) == 1; break;
    case SPK_P2TR: ok = segwit_addr_encode(buf, "bc", 1, s + 2, 32) == 1; break;
    case SPK_P2PKH:
    case SPK_P2SH: {
        if (!b58_sha256_impl) return false;
        size_t sz = sizeof(buf);
        bool pkh = spkType(s, n) == SPK_P2PKH;
        ok = b58check_enc(buf, &sz, pkh ? 0x00 : 0x05, pkh ? s + 3 : s + 2, 20);
        break;
    }
    default: return false;
    }
    if (!ok) return false;
    size_t l = strlen(buf);
    if (l + 1 > len) return false;
    memcpy(out, buf, l + 1);
    return true;
}

} // namespace hc
