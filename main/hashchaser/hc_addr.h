// hcukOS beta5 - scriptPubKey -> Bitcoin mainnet address (bech32 / bech32m / base58check)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace hc {
// returns false for scripts without an address form (bare P2PK, unknown); out = "" then
bool spkToAddress(const uint8_t *spk, int n, char *out, size_t len);
}
