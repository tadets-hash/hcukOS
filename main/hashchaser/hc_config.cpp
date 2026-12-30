// hcukOS (HashChaser) beta3 - pool slots, dedicated backups, pool profiles and schedules
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_config.h"
#include "hc_coin.h"
#include "hc_v2fw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "esp_log.h"
#include "nvs_config.h"
#include "psram_allocator.h"

static const char *TAG = "hc_config";

namespace hc {

static void key(char *buf, size_t len, int slot, const char *field)
{
    snprintf(buf, len, "hc_s%d_%s", slot + 1, field);
}

int slotCoin(int slot)
{
    if (slot < 0 || slot >= NUM_SLOTS) return COIN_AUTO;
    char k[24];
    key(k, sizeof(k), slot, "coin");
    int v = Config::cfgGetU16(k, COIN_AUTO);
    return v > COIN_AUTO && v < COIN_COUNT ? v : COIN_AUTO;
}

void freeSlot(SlotCfg &s)
{
    free(s.host); s.host = nullptr;
    free(s.user); s.user = nullptr;
    free(s.pass); s.pass = nullptr;
    free(s.sv2Auth); s.sv2Auth = nullptr;
}

// rc6 (X-03): SV2 authority key / channel type / require-auth of one endpoint.
// Slots 1/2 (not backups) keep the stock keys so the Settings / Stratum card and the Pools page agree.
static void sv2Key(char *buf, size_t len, int slot, bool backup, const char *field)
{
    snprintf(buf, len, backup ? "hc_b%d_%s" : "hc_s%d_%s", slot + 1, field);
}

void loadSv2Opts(int slot, bool backup, SlotCfg &out)
{
    char k[24];
    free(out.sv2Auth);
    out.sv2Auth = nullptr;
    if (slot < 0 || slot >= NUM_SLOTS) {
        out.sv2Auth = strdup("");
        out.sv2Channel = 0;
        out.sv2RequireAuth = false;
        return;
    }
    if (!backup && slot == 0) {
        out.sv2Auth = Config::getSV2AuthorityPubkey();
        out.sv2Channel = Config::getSV2ChannelType();
        out.sv2RequireAuth = Config::isSV2RequireAuth();
    } else if (!backup && slot == 1) {
        out.sv2Auth = Config::getFallbackSV2AuthorityPubkey();
        out.sv2Channel = Config::getFallbackSV2ChannelType();
        out.sv2RequireAuth = Config::isFallbackSV2RequireAuth();
    } else {
        sv2Key(k, sizeof(k), slot, backup, "sv2pk");   out.sv2Auth = Config::cfgGetStrAlloc(k, "");
        sv2Key(k, sizeof(k), slot, backup, "sv2ch");   out.sv2Channel = Config::cfgGetU16(k, 0);
        sv2Key(k, sizeof(k), slot, backup, "sv2auth"); out.sv2RequireAuth = Config::cfgGetU16(k, 0) != 0;
    }
    if (!out.sv2Auth) out.sv2Auth = strdup("");
    if (out.sv2Channel != 1) out.sv2Channel = 0;
}

static bool okStr(const char *s, size_t max);
static void saveSv2Opts(int slot, bool backup, JsonObjectConst o)
{
    if (slot < 0 || slot >= NUM_SLOTS) return;
    char k[24];
    bool stock = !backup && slot < 2;
    if (o["sv2AuthorityPubkey"].is<const char *>()) {
        const char *v = o["sv2AuthorityPubkey"].as<const char *>();
        if (okStr(v, 80)) {
            if (stock && slot == 0) Config::setSV2AuthorityPubkey(v);
            else if (stock) Config::setFallbackSV2AuthorityPubkey(v);
            else { sv2Key(k, sizeof(k), slot, backup, "sv2pk"); Config::cfgSetStr(k, v); }
        }
    }
    if (!o["sv2ChannelType"].isNull()) {
        uint16_t v = o["sv2ChannelType"].as<int>() == 1 ? 1 : 0;
        if (stock && slot == 0) Config::setSV2ChannelType(v);
        else if (stock) Config::setFallbackSV2ChannelType(v);
        else { sv2Key(k, sizeof(k), slot, backup, "sv2ch"); Config::cfgSetU16(k, v); }
    }
    if (o["sv2RequireAuth"].is<bool>()) {
        bool v = o["sv2RequireAuth"].as<bool>();
        if (stock && slot == 0) Config::setSV2RequireAuth(v);
        else if (stock) Config::setFallbackSV2RequireAuth(v);
        else { sv2Key(k, sizeof(k), slot, backup, "sv2auth"); Config::cfgSetU16(k, v ? 1 : 0); }
    }
}

void loadSlot(int slot, SlotCfg &out)
{
    char k[24];
    freeSlot(out);
    if (slot < 0 || slot >= NUM_SLOTS) {
        out.host = strdup("");
        out.user = strdup("");
        out.pass = strdup("");
        out.enabled = false;
        return;
    }
    key(k, sizeof(k), slot, "en");
    out.enabled = Config::cfgGetU16(k, 1) != 0;
    if (slot == 0) {
        out.host = Config::getStratumURL();
        out.port = Config::getStratumPortNumber();
        out.user = Config::getStratumUser();
        out.pass = Config::getStratumPass();
        out.tls = Config::isStratumTLS();
        out.enonceSub = Config::isStratumEnonceSubscribe();
        out.protocol = Config::getStratumProtocol();
    } else if (slot == 1) {
        out.host = Config::getStratumFallbackURL();
        out.port = Config::getStratumFallbackPortNumber();
        out.user = Config::getStratumFallbackUser();
        out.pass = Config::getStratumFallbackPass();
        out.tls = Config::isStratumFallbackTLS();
        out.enonceSub = Config::isStratumFallbackEnonceSubscribe();
        out.protocol = Config::getFallbackStratumProtocol();
    } else {
        key(k, sizeof(k), slot, "url");  out.host = Config::cfgGetStrAlloc(k, "");
        key(k, sizeof(k), slot, "port"); out.port = Config::cfgGetU16(k, 3333);
        key(k, sizeof(k), slot, "user"); out.user = Config::cfgGetStrAlloc(k, "");
        key(k, sizeof(k), slot, "pass"); out.pass = Config::cfgGetStrAlloc(k, "x");
        key(k, sizeof(k), slot, "tls");  out.tls = Config::cfgGetU16(k, 0) != 0;
        key(k, sizeof(k), slot, "esub"); out.enonceSub = Config::cfgGetU16(k, 0) != 0;
        key(k, sizeof(k), slot, "proto"); out.protocol = Config::cfgGetU16(k, 0) == 1 ? 1 : 0; // rc6
    }
    if (!out.host) out.host = strdup("");
    if (!out.user) out.user = strdup("");
    if (!out.pass) out.pass = strdup("");
    key(k, sizeof(k), slot, "sdiff");
    out.suggestDiff = (uint32_t) Config::cfgGetU64(k, 0);
    loadSv2Opts(slot, false, out);
}

static void bkey(char *buf, size_t len, int slot, const char *field)
{
    snprintf(buf, len, "hc_b%d_%s", slot + 1, field);
}

void loadBackup(int slot, SlotCfg &out)
{
    char k[24];
    freeSlot(out);
    if (slot < 0 || slot >= NUM_SLOTS) {
        out.host = strdup(""); out.user = strdup(""); out.pass = strdup("");
        out.enabled = false;
        return;
    }
    bkey(k, sizeof(k), slot, "en");   out.enabled = Config::cfgGetU16(k, 0) != 0;
    bkey(k, sizeof(k), slot, "url");  out.host = Config::cfgGetStrAlloc(k, "");
    bkey(k, sizeof(k), slot, "port"); out.port = Config::cfgGetU16(k, 3333);
    bkey(k, sizeof(k), slot, "user"); out.user = Config::cfgGetStrAlloc(k, "");
    bkey(k, sizeof(k), slot, "pass"); out.pass = Config::cfgGetStrAlloc(k, "x");
    bkey(k, sizeof(k), slot, "tls");  out.tls = Config::cfgGetU16(k, 0) != 0;
    bkey(k, sizeof(k), slot, "esub"); out.enonceSub = Config::cfgGetU16(k, 0) != 0;
    bkey(k, sizeof(k), slot, "proto"); out.protocol = Config::cfgGetU16(k, 0) == 1 ? 1 : 0; // rc6
    if (!out.host) out.host = strdup("");
    if (!out.user) out.user = strdup("");
    if (!out.pass) out.pass = strdup("");
    key(k, sizeof(k), slot, "sdiff"); // rc.2: a backup suggests the same difficulty as its pool
    out.suggestDiff = (uint32_t) Config::cfgGetU64(k, 0);
    loadSv2Opts(slot, true, out);
}

bool backupUsable(int slot)
{
    SlotCfg b;
    loadBackup(slot, b);
    bool ok = b.enabled && b.host && b.host[0];
    freeSlot(b);
    return ok;
}

static bool okStr(const char *s, size_t max)
{
    if (!s) return false;
    size_t n = strlen(s);
    if (n > max) return false;
    for (size_t i = 0; i < n; i++) if ((unsigned char) s[i] < 0x20) return false;
    return true;
}

// v2: coinbase verification of pools 3-6 and of every backup (pools 1/2 keep the stock keys)
static void saveVerify(int slot, bool backup, JsonObjectConst o)
{
    char k[16];
    auto kk = [&](const char *f) { snprintf(k, sizeof(k), backup ? "hc_b%d_%s" : "hc_s%d_%s", slot + 1, f); return k; };
    bool stock = !backup && slot < 2;
    if (!o["verifyMode"].isNull()) {
        uint16_t m = (uint16_t) clampInt(o["verifyMode"].as<int>(), 0, 2);
        if (stock) Config::setCoinbaseVerifyMode(slot, m);
        else Config::cfgSetU16(kk("cbv"), m);
    }
    if (!o["verifyMaxFee"].isNull()) {
        uint16_t f = (uint16_t) clampInt(o["verifyMaxFee"].as<int>(), 0, 1000); // tenths of a percent
        if (stock) Config::setCoinbaseMaxFee(slot, f);
        else Config::cfgSetU16(kk("cbf"), f);
    }
    if (o["verifyForce"].is<bool>()) {
        bool f = o["verifyForce"].as<bool>();
        if (stock) Config::setCoinbaseVerifyForce(slot, f);
        else Config::cfgSetU16(kk("cbx"), f ? 1 : 0);
    }
}

static void verifyToJson(int slot, bool backup, JsonObject o)
{
    o["verifyMode"] = v2VerifyMode(slot, backup);
    o["verifyMaxFee"] = v2VerifyMaxFee(slot, backup);
    o["verifyForce"] = v2VerifyForce(slot, backup);
}

static void saveBackup(int slot, JsonObjectConst o)
{
    char k[24];
    if (o["enabled"].is<bool>()) { bkey(k, sizeof(k), slot, "en"); Config::cfgSetU16(k, o["enabled"].as<bool>() ? 1 : 0); }
    const char *url = o["url"].is<const char *>() ? o["url"].as<const char *>() : nullptr;
    const char *user = o["user"].is<const char *>() ? o["user"].as<const char *>() : nullptr;
    const char *pass = o["password"].is<const char *>() ? o["password"].as<const char *>() : nullptr;
    if (url && okStr(url, 127)) { bkey(k, sizeof(k), slot, "url"); Config::cfgSetStr(k, url); }
    if (user && okStr(user, 127)) { bkey(k, sizeof(k), slot, "user"); Config::cfgSetStr(k, user); }
    if (pass && pass[0] && okStr(pass, 63)) { bkey(k, sizeof(k), slot, "pass"); Config::cfgSetStr(k, pass); }
    if (o["port"].is<uint16_t>()) { bkey(k, sizeof(k), slot, "port"); Config::cfgSetU16(k, o["port"].as<uint16_t>()); }
    if (o["tls"].is<bool>()) { bkey(k, sizeof(k), slot, "tls"); Config::cfgSetU16(k, o["tls"].as<bool>() ? 1 : 0); }
    if (o["enonceSubscribe"].is<bool>()) { bkey(k, sizeof(k), slot, "esub"); Config::cfgSetU16(k, o["enonceSubscribe"].as<bool>() ? 1 : 0); }
    if (!o["protocol"].isNull() && o["protocol"].is<long long>()) { // rc6 (X-03)
        bkey(k, sizeof(k), slot, "proto");
        Config::cfgSetU16(k, o["protocol"].as<int>() == 1 ? 1 : 0);
    }
    saveSv2Opts(slot, true, o);
    saveVerify(slot, true, o);
}

int getRecheckMin()
{
    return clampRecheckMin(Config::cfgGetU16("hc_rchk", RECHECK_DEFAULT_MIN));
}

void setRecheckMin(int m)
{
    Config::cfgSetU16("hc_rchk", (uint16_t) clampRecheckMin(m));
}

void saveSlot(int slot, JsonObjectConst o)
{
    if (slot < 0 || slot >= NUM_SLOTS) return;
    char k[24];
    if (o["backup"].is<JsonObjectConst>()) {
        saveBackup(slot, o["backup"].as<JsonObjectConst>());
    }
    // name is a string in the POST body; accept any string-like JSON value
    if (!o["name"].isNull()) {
        const char *src = o["name"].as<const char *>();
        char name[25];
        snprintf(name, sizeof(name), "%s", src ? src : "");
        for (char *c = name; *c; c++) if ((unsigned char) *c < 0x20) *c = ' ';
        key(k, sizeof(k), slot, "name");
        Config::cfgSetStr(k, name);
        ESP_LOGI(TAG, "slot %d name '%s'", slot + 1, name);
    }
    if (o["coin"].is<const char *>()) {
        int cid = coinFromTicker(o["coin"].as<const char *>());
        if (cid >= 0) {
            key(k, sizeof(k), slot, "coin");
            if ((int) Config::cfgGetU16(k, 0) != cid) Config::cfgSetU16(k, (uint16_t) cid);
        }
    }
    if (o["enabled"].is<bool>()) {
        key(k, sizeof(k), slot, "en");
        Config::cfgSetU16(k, o["enabled"].as<bool>() ? 1 : 0);
    }
    // rc.2 (item 17): per-pool mining.suggest_difficulty (0 = use the global Settings value)
    if (!o["suggestDiff"].isNull()) {
        double sd = o["suggestDiff"].as<double>();
        uint64_t v = sd > 0 ? (uint64_t) (sd > 4294967295.0 ? 4294967295.0 : sd) : 0;
        key(k, sizeof(k), slot, "sdiff");
        if (Config::cfgGetU64(k, 0) != v) Config::cfgSetU64(k, v);
    }
    saveVerify(slot, false, o);
    // rc6 (X-03): per-slot protocol. Slots 1/2 = stock keys (sv2_proto / fbsv2_proto).
    if (!o["protocol"].isNull() && (o["protocol"].is<long long>() || o["protocol"].is<bool>())) {
        uint16_t pr = o["protocol"].as<int>() == 1 ? 1 : 0;
        if (slot == 0) Config::setStratumProtocol(pr);
        else if (slot == 1) Config::setFallbackStratumProtocol(pr);
        else { key(k, sizeof(k), slot, "proto"); Config::cfgSetU16(k, pr); }
    }
    saveSv2Opts(slot, false, o);
    const char *url = o["url"].is<const char *>() ? o["url"].as<const char *>() : nullptr;
    const char *user = o["user"].is<const char *>() ? o["user"].as<const char *>() : nullptr;
    const char *pass = o["password"].is<const char *>() ? o["password"].as<const char *>() : nullptr;
    bool hasPort = o["port"].is<uint16_t>();
    uint16_t port = hasPort ? o["port"].as<uint16_t>() : 0;
    bool hasTls = o["tls"].is<bool>();
    bool tls = hasTls ? o["tls"].as<bool>() : false;
    bool hasEsub = o["enonceSubscribe"].is<bool>();
    bool esub = hasEsub ? o["enonceSubscribe"].as<bool>() : false;

    // basic input hardening (same spirit as stock: no control chars, sane lengths)
    auto ok = [](const char *s, size_t max) {
        if (!s) return false;
        size_t n = strlen(s);
        if (n > max) return false;
        for (size_t i = 0; i < n; i++) if ((unsigned char) s[i] < 0x20) return false;
        return true;
    };
    if (url && !ok(url, 127)) url = nullptr;
    if (user && !ok(user, 127)) user = nullptr;
    if (pass && !ok(pass, 63)) pass = nullptr;

    if (slot == 0) {
        if (url) Config::setStratumURL(url);
        if (user) Config::setStratumUser(user);
        if (pass) Config::setStratumPass(pass);
        if (hasPort) Config::setStratumPortNumber(port);
        if (hasTls) Config::setStratumTLS(tls);
        if (hasEsub) Config::setStratumEnonceSubscribe(esub);
    } else if (slot == 1) {
        if (url) Config::setStratumFallbackURL(url);
        if (user) Config::setStratumFallbackUser(user);
        if (pass) Config::setStratumFallbackPass(pass);
        if (hasPort) Config::setStratumFallbackPortNumber(port);
        if (hasTls) Config::setStratumFallbackTLS(tls);
        if (hasEsub) Config::setStratumFallbackEnonceSubscribe(esub);
    } else {
        if (url) { key(k, sizeof(k), slot, "url"); Config::cfgSetStr(k, url); }
        if (user) { key(k, sizeof(k), slot, "user"); Config::cfgSetStr(k, user); }
        if (pass) { key(k, sizeof(k), slot, "pass"); Config::cfgSetStr(k, pass); }
        if (hasPort) { key(k, sizeof(k), slot, "port"); Config::cfgSetU16(k, port); }
        if (hasTls) { key(k, sizeof(k), slot, "tls"); Config::cfgSetU16(k, tls ? 1 : 0); }
        if (hasEsub) { key(k, sizeof(k), slot, "esub"); Config::cfgSetU16(k, esub ? 1 : 0); }
    }
}

void slotName(int slot, char *buf, size_t len)
{
    if (!buf || !len) return;
    buf[0] = 0;
    if (slot < 0 || slot >= NUM_SLOTS) return;
    char k[24];
    key(k, sizeof(k), slot, "name");
    char *name = Config::cfgGetStrAlloc(k, "");
    if (name && name[0]) {
        snprintf(buf, len, "%s", name);
    } else {
        SlotCfg s;
        loadSlot(slot, s);
        snprintf(buf, len, "%s", s.host ? s.host : "");
        freeSlot(s);
    }
    free(name);
}

void slotToJson(int slot, JsonObject obj, bool includePassword)
{
    SlotCfg s;
    loadSlot(slot, s);
    obj["slot"] = slot + 1;
    char k[24];
    key(k, sizeof(k), slot, "name");
    char *name = Config::cfgGetStrAlloc(k, "");
    obj["name"] = name ? name : "";
    free(name);
    obj["coin"] = coinTicker(slotCoin(slot)); // "Auto" or a ticker
    obj["url"] = s.host;
    obj["port"] = s.port;
    obj["user"] = s.user;
    if (includePassword) obj["password"] = s.pass;
    obj["tls"] = s.tls;
    obj["enonceSubscribe"] = s.enonceSub;
    obj["protocol"] = s.protocol;
    obj["sv2AuthorityPubkey"] = s.sv2Auth ? s.sv2Auth : "";
    obj["sv2ChannelType"] = s.sv2Channel;
    obj["sv2RequireAuth"] = s.sv2RequireAuth;
    obj["enabled"] = s.enabled;
    obj["suggestDiff"] = s.suggestDiff; // rc.2, additive
    obj["stock"] = slot < 2;
    verifyToJson(slot, false, obj);
    freeSlot(s);
    SlotCfg b;
    loadBackup(slot, b);
    JsonObject bo = obj["backup"].to<JsonObject>();
    bo["enabled"] = b.enabled;
    bo["url"] = b.host;
    bo["port"] = b.port;
    bo["user"] = b.user;
    if (includePassword) bo["password"] = b.pass;
    bo["tls"] = b.tls;
    bo["enonceSubscribe"] = b.enonceSub;
    bo["protocol"] = b.protocol;
    bo["sv2AuthorityPubkey"] = b.sv2Auth ? b.sv2Auth : "";
    bo["sv2ChannelType"] = b.sv2Channel;
    bo["sv2RequireAuth"] = b.sv2RequireAuth;
    verifyToJson(slot, true, bo);
    freeSlot(b);
}

bool isEnabled()
{
    return Config::cfgGetU16("hc_en", 0) != 0;
}

void setEnabled(bool en)
{
    Config::cfgSetU16("hc_en", en ? 1 : 0);
}

// ---------------------------------------------------------------- rc.2 (item 14): fresh-install donation defaults
// Pool A: 256 Foundation Hydrapool (blocks pay the foundation; the user is a label), backup solo.ckpool.org.
// Pool B: Justice for Fury on DirectPool (shared pool, pays the address), backup public-pool.io shared port.
static const char *const DFLT_A_USER = "bc1qce93hy5rhg02s6aeu7mfdvxg76x66pqqtrvzs3.SortemVenor";
static const char *const DFLT_B_USER = "bc1qjrgpckpzygr3k2805zkrtaljq72yhevacw6p84.SortemVenor";

void factoryDefaults(JsonDocument &doc)
{
    doc[NVS_CONFIG_STRATUM_URL] = "pool.256foundation.org";
    doc[NVS_CONFIG_STRATUM_PORT] = 3333;
    doc[NVS_CONFIG_STRATUM_USER] = DFLT_A_USER;
    doc[NVS_CONFIG_STRATUM_PASS] = "x";
    doc[NVS_CONFIG_STRATUM_FALLBACK_URL] = "stratum.directpool.io";
    doc[NVS_CONFIG_STRATUM_FALLBACK_PORT] = 3333;
    doc[NVS_CONFIG_STRATUM_FALLBACK_USER] = DFLT_B_USER;
    doc[NVS_CONFIG_STRATUM_FALLBACK_PASS] = "x";
    doc["hc_s1_name"] = "256 Foundation";
    doc["hc_s2_name"] = "Justice for Fury";
    doc["hc_b1_en"] = 1;
    doc["hc_b1_url"] = "solo.ckpool.org";
    doc["hc_b1_port"] = 3333;
    doc["hc_b1_user"] = DFLT_A_USER;
    doc["hc_b1_pass"] = "x";
    doc["hc_b2_en"] = 1;
    doc["hc_b2_url"] = "public-pool.io";
    doc["hc_b2_port"] = 13333;
    doc["hc_b2_user"] = DFLT_B_USER;
    doc["hc_b2_pass"] = "x";
    doc["hc_base"] = "{\"percent\":[50,50,0,0,0,0],\"poolOn\":[true,true,false,false,false,false]}";
    doc["hc_en"] = 1;
    doc["hc_dflt"] = 1;
    // rc.3 (item 4): the stock pool mode (manager off / safe mode) also splits 50/50 between the same two pools
    doc[NVS_CONFIG_POOL_MODE] = 1;          // dual pool
    doc[NVS_CONFIG_POOL_MODE_BALANCE] = 50; // 50 % primary / 50 % fallback
    ESP_LOGI(TAG, "fresh install: donation defaults set (50 %% 256 Foundation / 50 %% Justice for Fury)");
}

bool defaultsActive()
{
    // rc.3: also true with the manager off when the stock dual-pool mode splits between the two default pools
    if (Config::cfgGetU16("hc_dflt", 0) == 0 || (!isEnabled() && Config::getPoolMode() != 1)) return false;
    char *a = Config::getStratumUser();
    char *b = Config::getStratumFallbackUser();
    bool same = a && b && !strcmp(a, DFLT_A_USER) && !strcmp(b, DFLT_B_USER);
    free(a);
    free(b);
    return same;
}

bool parseSchedule(JsonVariantConst v, ScheduleCfg &s)
{
    if (!v.is<JsonObjectConst>()) return false;
    ScheduleCfg n;
    const char *name = v["name"].is<const char *>() ? v["name"].as<const char *>() : "Schedule";
    snprintf(n.name, sizeof(n.name), "%s", name);
    for (char *c = n.name; *c; c++) if ((unsigned char) *c < 0x20) *c = ' ';
    n.enabled = v["enabled"].as<bool>();
    n.days = (uint8_t) (v["days"].as<int>() & 0x7f);
    n.start = (uint16_t) clampInt(v["start"].as<int>(), 0, 1439);
    n.end = (uint16_t) clampInt(v["end"].as<int>(), 0, 1439);
    n.freq = (uint16_t) clampInt(v["frequency"].as<int>(), 0, 2000);
    n.mv = (uint16_t) clampInt(v["coreVoltage"].as<int>(), 0, 2000);
    n.pause = v["pause"] | false;
    n.hasProfile = parseProfile(v["profile"], n.profile);
    s = n;
    return true;
}

void scheduleToJson(const ScheduleCfg &s, JsonObject o)
{
    o["name"] = s.name;
    o["enabled"] = s.enabled;
    o["days"] = s.days;
    o["start"] = s.start;
    o["end"] = s.end;
    o["frequency"] = s.freq;
    o["coreVoltage"] = s.mv;
    o["pause"] = s.pause;
    if (s.hasProfile) profileToJson(s.profile, o["profile"].to<JsonObject>());
}

void loadState(HcState &st)
{
    // reset in place: no large HcState temporary on the caller's stack
    st.base = PoolProfile();
    for (int i = 0; i < MAX_SCHEDULES; i++) st.sched[i] = ScheduleCfg();
    st.numSched = 0;
    st.enabled = isEnabled();
    st.recheckMin = getRecheckMin();

    PSRAMAllocator allocator;
    char *base = Config::cfgGetStrAlloc("hc_base", "");
    if (base && base[0]) {
        JsonDocument doc(&allocator);
        if (deserializeJson(doc, base) == DeserializationError::Ok) {
            parseProfile(doc.as<JsonVariantConst>(), st.base);
        } else {
            ESP_LOGW(TAG, "hc_base parse error, using defaults");
        }
    }
    free(base);

    char *sch = Config::cfgGetStrAlloc("hc_sched", "");
    if (sch && sch[0]) {
        JsonDocument doc(&allocator);
        if (deserializeJson(doc, sch) == DeserializationError::Ok) {
            for (JsonVariantConst v : doc.as<JsonArrayConst>()) {
                if (st.numSched >= MAX_SCHEDULES) break;
                if (parseSchedule(v, st.sched[st.numSched])) st.numSched++;
            }
        } else {
            ESP_LOGW(TAG, "hc_sched parse error, ignoring schedules");
        }
    }
    free(sch);

    // item 12a: hashing-profile schedules. Migration from alpha.x / earlier v2 builds: while "hc_perf" was never
    // written, the frequency / voltage / pause settings of the existing pool-split schedules become profile
    // schedules with the same name, days and window (first 4 that set any of them). Nothing in hc_sched is changed.
    for (int i = 0; i < MAX_PERF_SCHEDULES; i++) st.perf[i] = PerfCfg();
    st.numPerf = 0;
    char *pf = Config::cfgGetStrAlloc("hc_perf", "\x01");
    bool havePerf = pf && strcmp(pf, "\x01") != 0;
    if (havePerf && pf[0]) {
        JsonDocument doc(&allocator);
        if (deserializeJson(doc, pf) == DeserializationError::Ok) {
            for (JsonVariantConst v : doc.as<JsonArrayConst>()) {
                if (st.numPerf >= MAX_PERF_SCHEDULES) break;
                if (parsePerf(v, st.perf[st.numPerf])) st.numPerf++;
            }
        } else {
            ESP_LOGW(TAG, "hc_perf parse error, ignoring profile schedules");
        }
    } else if (!havePerf) {
        for (int i = 0; i < st.numSched && st.numPerf < MAX_PERF_SCHEDULES; i++) {
            const ScheduleCfg &o = st.sched[i];
            if (!o.freq && !o.mv && !o.pause) continue;
            PerfCfg &d = st.perf[st.numPerf++];
            memcpy(d.name, o.name, sizeof(d.name));
            d.enabled = o.enabled;
            d.days = o.days;
            d.start = o.start;
            d.end = o.end;
            d.freq = o.freq;
            d.mv = o.mv;
            d.pause = o.pause;
        }
        if (st.numPerf) ESP_LOGI(TAG, "item 12a: %d hashing profile(s) taken over from the existing schedules", st.numPerf);
        savePerf(st.perf, st.numPerf); // remember that the split was done (writes "[]" when there was nothing)
    }
    free(pf);
}

void saveBase(const PoolProfile &p)
{
    PSRAMAllocator allocator;
    JsonDocument doc(&allocator);
    profileToJson(p, doc.to<JsonObject>());
    std::string out;
    serializeJson(doc, out);
    Config::cfgSetStr("hc_base", out.c_str());
}

void saveSchedules(const ScheduleCfg *s, int n)
{
    PSRAMAllocator allocator;
    JsonDocument doc(&allocator);
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < n && i < MAX_SCHEDULES; i++) {
        scheduleToJson(s[i], arr.add<JsonObject>());
    }
    std::string out;
    serializeJson(doc, out);
    Config::cfgSetStr("hc_sched", out.c_str());
}

// ---------------------------------------------------------------- item 12a: hashing-profile / pause schedules
bool parsePerf(JsonVariantConst v, PerfCfg &s)
{
    if (!v.is<JsonObjectConst>()) return false;
    PerfCfg n;
    const char *name = v["name"].is<const char *>() ? v["name"].as<const char *>() : "Profile";
    snprintf(n.name, sizeof(n.name), "%s", name);
    for (char *c = n.name; *c; c++) if ((unsigned char) *c < 0x20) *c = ' ';
    n.enabled = v["enabled"].as<bool>();
    n.days = (uint8_t) (v["days"].as<int>() & 0x7f);
    n.start = (uint16_t) clampInt(v["start"].as<int>(), 0, 1439);
    n.end = (uint16_t) clampInt(v["end"].as<int>(), 0, 1439);
    n.freq = (uint16_t) clampInt(v["frequency"].as<int>(), 0, 2000);
    n.mv = (uint16_t) clampInt(v["coreVoltage"].as<int>(), 0, 2000);
    n.pause = v["pause"] | false;
    s = n;
    return true;
}

void perfToJson(const PerfCfg &s, JsonObject o)
{
    o["name"] = s.name;
    o["enabled"] = s.enabled;
    o["days"] = s.days;
    o["start"] = s.start;
    o["end"] = s.end;
    o["frequency"] = s.freq;
    o["coreVoltage"] = s.mv;
    o["pause"] = s.pause;
}

void savePerf(const PerfCfg *s, int n)
{
    PSRAMAllocator allocator;
    JsonDocument doc(&allocator);
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < n && i < MAX_PERF_SCHEDULES; i++) perfToJson(s[i], arr.add<JsonObject>());
    std::string out;
    serializeJson(doc, out);
    Config::cfgSetStr("hc_perf", out.c_str());
}

} // namespace hc

