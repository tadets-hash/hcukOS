// hcukOS beta3 - pool profile <-> JSON (header-only so the host tests can use it)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ArduinoJson.h"
#include "hc_core.h"
#include "hc_v2.h"

namespace hc {

// beta3: percentage split only (see hc_config.h)
struct PoolProfile {
    // per-pool share (normalised to sum 100 over enabled pools) + on/off
    uint8_t pct[NUM_POOLS] = {100, 0, 0, 0, 0, 0};       // whole percent (logs / older code paths)
    uint16_t centi[NUM_POOLS] = {10000, 0, 0, 0, 0, 0};  // v2: hundredths of a percent, sums to 10000 (used by the split)
    uint8_t onMask = 0x01;
};

inline bool parseProfile(JsonVariantConst v, PoolProfile &p)
{
    if (!v.is<JsonObjectConst>()) return false;
    PoolProfile n;
    // beta3: only the percentage split exists. Older keys (mode, overflowOn, lockGh, primary,
    // overflow, primaryBackups, overflowBackups) from beta1/beta2 profiles are ignored; a profile
    // without "percent" becomes "pool 1 = 100 %".
    {
        int in[NUM_POOLS] = {100, 0, 0, 0, 0, 0};
        int inC[NUM_POOLS] = {10000, 0, 0, 0, 0, 0}; // v2: two decimals
        bool on[NUM_POOLS] = {true, false, false, false, false, false};
        JsonArrayConst pa = v["percent"].as<JsonArrayConst>();
        if (!pa.isNull()) {
            int i = 0;
            for (JsonVariantConst x : pa) {
                if (i >= NUM_POOLS) break;
                double d = x.as<double>();
                inC[i] = centiFromDouble(d);
                in[i++] = clampInt((int) lround(d > 0 ? d : 0), 0, 100);
            }
            for (; i < NUM_POOLS; i++) { in[i] = 0; inC[i] = 0; }
        }
        JsonArrayConst oa = v["poolOn"].as<JsonArrayConst>();
        if (!oa.isNull()) {
            int i = 0;
            for (JsonVariantConst x : oa) { if (i >= NUM_POOLS) break; on[i++] = x.as<bool>(); }
            for (; i < NUM_POOLS; i++) on[i] = false;
        } else if (!pa.isNull()) {
            for (int i = 0; i < NUM_POOLS; i++) on[i] = in[i] > 0;
        }
        int out[NUM_POOLS], outC[NUM_POOLS];
        if (normalizePercents(in, on, NUM_POOLS, out) == 0) {
            // nothing enabled: fall back to pool 1 only
            for (int i = 0; i < NUM_POOLS; i++) { out[i] = i == 0 ? 100 : 0; on[i] = i == 0; inC[i] = i == 0 ? 10000 : 0; }
        }
        if (normalizeCenti(inC, on, NUM_POOLS, outC) == 0) {
            for (int i = 0; i < NUM_POOLS; i++) outC[i] = i == 0 ? 10000 : 0;
        }
        n.onMask = 0;
        for (int i = 0; i < NUM_POOLS; i++) {
            n.pct[i] = (uint8_t) out[i];
            n.centi[i] = (uint16_t) outC[i];
            if (on[i] && outC[i] > 0) n.onMask |= (uint8_t) (1u << i);
        }
    }
    p = n;
    return true;
}

inline void profileToJson(const PoolProfile &p, JsonObject o)
{
    JsonArray pa = o["percent"].to<JsonArray>();
    JsonArray oa = o["poolOn"].to<JsonArray>();
    for (int i = 0; i < NUM_POOLS; i++) {
        // v2: two decimals (integers stay integers, so older firmware reads them unchanged)
        if (p.centi[i] % 100 == 0) pa.add(p.centi[i] / 100);
        else pa.add(p.centi[i] / 100.0);
        oa.add((p.onMask >> i) & 1 ? true : false);
    }
}

} // namespace hc
