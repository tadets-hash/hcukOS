// hcukOS (HashChaser) beta2 - pool slots, dedicated backups, pool profiles and schedules
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_config.h"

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

void freeSlot(SlotCfg &s)
{
    free(s.host); s.host = nullptr;
    free(s.user); s.user = nullptr;
    free(s.pass); s.pass = nullptr;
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
        out.protocol = 0;
    }
    if (!out.host) out.host = strdup("");
    if (!out.user) out.user = strdup("");
    if (!out.pass) out.pass = strdup("");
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
    out.protocol = 0;
    if (!out.host) out.host = strdup("");
    if (!out.user) out.user = strdup("");
    if (!out.pass) out.pass = strdup("");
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
    if (o["name"].is<const char *>()) {
        char name[25];
        snprintf(name, sizeof(name), "%s", o["name"].as<const char *>());
        for (char *c = name; *c; c++) if ((unsigned char) *c < 0x20) *c = ' ';
        key(k, sizeof(k), slot, "name");
        Config::cfgSetStr(k, name);
    }
    if (o["enabled"].is<bool>()) {
        key(k, sizeof(k), slot, "en");
        Config::cfgSetU16(k, o["enabled"].as<bool>() ? 1 : 0);
    }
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
    obj["url"] = s.host;
    obj["port"] = s.port;
    obj["user"] = s.user;
    if (includePassword) obj["password"] = s.pass;
    obj["tls"] = s.tls;
    obj["enonceSubscribe"] = s.enonceSub;
    obj["protocol"] = s.protocol;
    obj["enabled"] = s.enabled;
    obj["stock"] = slot < 2;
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

static int8_t parseSlot(JsonVariantConst v, int8_t def)
{
    if (v.isNull()) return def;
    int s = v.as<int>(); // 1-based in JSON, 0 = none
    if (s < 1 || s > NUM_SLOTS) return -1;
    return (int8_t) (s - 1);
}

bool parseProfile(JsonVariantConst v, PoolProfile &p)
{
    if (!v.is<JsonObjectConst>()) return false;
    PoolProfile n;
    int mode = v["mode"].as<int>();
    n.mode = mode == 1 ? MODE_LOCKED : (mode == 2 ? MODE_PERCENT : MODE_SINGLE);
    // beta2: "overflowOn": true/false = overflow toggle (locked + overflow / percentage mode)
    if (v["overflowOn"].is<bool>()) n.mode = v["overflowOn"].as<bool>() ? MODE_LOCKED : MODE_PERCENT;
    float lock = v["lockGh"].as<float>();
    if (!(lock >= 0)) lock = 0;
    if (lock > 1000000.0f) lock = 1000000.0f;
    n.lockGh = lock;
    n.primary = parseSlot(v["primary"], 0);
    if (n.primary < 0) n.primary = 0;
    n.overflow = parseSlot(v["overflow"], -1);
    // percentage mode
    {
        int in[NUM_POOLS] = {100, 0, 0, 0, 0, 0};
        bool on[NUM_POOLS] = {true, false, false, false, false, false};
        JsonArrayConst pa = v["percent"].as<JsonArrayConst>();
        if (!pa.isNull()) {
            int i = 0;
            for (JsonVariantConst x : pa) { if (i >= NUM_POOLS) break; in[i++] = clampInt(x.as<int>(), 0, 100); }
            for (; i < NUM_POOLS; i++) in[i] = 0;
        }
        JsonArrayConst oa = v["poolOn"].as<JsonArrayConst>();
        if (!oa.isNull()) {
            int i = 0;
            for (JsonVariantConst x : oa) { if (i >= NUM_POOLS) break; on[i++] = x.as<bool>(); }
            for (; i < NUM_POOLS; i++) on[i] = false;
        } else if (!pa.isNull()) {
            for (int i = 0; i < NUM_POOLS; i++) on[i] = in[i] > 0;
        }
        int out[NUM_POOLS];
        if (normalizePercents(in, on, NUM_POOLS, out) == 0) {
            // nothing enabled: fall back to pool 1 only
            for (int i = 0; i < NUM_POOLS; i++) { out[i] = i == 0 ? 100 : 0; on[i] = i == 0; }
        }
        n.onMask = 0;
        for (int i = 0; i < NUM_POOLS; i++) {
            n.pct[i] = (uint8_t) out[i];
            if (on[i]) n.onMask |= (uint8_t) (1u << i);
        }
    }
    for (int i = 0; i < MAX_BACKUPS; i++) { n.pBackups[i] = -1; n.oBackups[i] = -1; }
    JsonArrayConst pb = v["primaryBackups"].as<JsonArrayConst>();
    int j = 0;
    for (JsonVariantConst b : pb) {
        int8_t s = parseSlot(b, -1);
        if (s >= 0 && j < MAX_BACKUPS) n.pBackups[j++] = s;
    }
    JsonArrayConst ob = v["overflowBackups"].as<JsonArrayConst>();
    j = 0;
    for (JsonVariantConst b : ob) {
        int8_t s = parseSlot(b, -1);
        if (s >= 0 && j < MAX_BACKUPS) n.oBackups[j++] = s;
    }
    p = n;
    return true;
}

void profileToJson(const PoolProfile &p, JsonObject o)
{
    o["mode"] = p.mode;
    o["lockGh"] = p.lockGh;
    o["primary"] = p.primary + 1;
    o["overflow"] = p.overflow >= 0 ? p.overflow + 1 : 0; // slot (beta1 format)
    o["overflowOn"] = p.mode == MODE_LOCKED;
    JsonArray pa = o["percent"].to<JsonArray>();
    JsonArray oa = o["poolOn"].to<JsonArray>();
    for (int i = 0; i < NUM_POOLS; i++) {
        pa.add(p.pct[i]);
        oa.add((p.onMask >> i) & 1 ? true : false);
    }
    JsonArray pb = o["primaryBackups"].to<JsonArray>();
    JsonArray ob = o["overflowBackups"].to<JsonArray>();
    for (int i = 0; i < MAX_BACKUPS; i++) {
        if (p.pBackups[i] >= 0) pb.add(p.pBackups[i] + 1);
        if (p.oBackups[i] >= 0) ob.add(p.oBackups[i] + 1);
    }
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

} // namespace hc
