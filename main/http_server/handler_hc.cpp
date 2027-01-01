// hcukOS (HashChaser) beta4/5 - REST API: /api/v2/hc/{status,pools,schedules,best,best/reset,splash...,
// beta5: templates,alerts,alerts/test,history,ui,quiet,mem,backup,restore}
// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdlib.h>
#include <string.h>
#include <string>

#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

#include "ArduinoJson.h"
#include "global_state.h"
#include "nvs_config.h"
#include "psram_allocator.h"
#include "../hashchaser/hc_config.h"
#include "../hashchaser/hc_logo.h"
#include "../hashchaser/hc_service.h"
#include "../hashchaser/hc_splash.h"
#include "../hashchaser/hc_lcd.h"
#include "../hashchaser/hc_guard.h"
#include "../hashchaser/hc_beta5.h"
#include "../hashchaser/hc_v2fw.h"
#include "../hashchaser/hc_version.h"
#include "../stratum/stratum_manager_hc.h"
#include "handler_hc.h"
#include "../hashchaser/hc_bfswitch.h"
#include "http_cors.h"
#include "http_utils.h"

// v2.0.0-alpha.3: a settings change counts as saved only when it reached flash; otherwise the answer says so
static esp_err_t sendNotPersisted(httpd_req_t *req, JsonDocument &resp)
{
    ESP_LOGE("http_hc", "settings flushed in RAM but not to flash (%s)", Config::lastError());
    httpd_resp_set_type(req, "application/json");
    resp["ok"] = false;
    resp["persisted"] = false;
    char msg[160];
    snprintf(msg, sizeof(msg), "could not write settings to flash (%s)", Config::lastError()[0] ? Config::lastError() : "unknown error");
    resp["error"] = msg;
    return sendJsonResponse(req, resp);
}

static const char *TAG = "http_hc";

static const char *subPath(httpd_req_t *req)
{
    const char *prefix = "/api/v2/hc/";
    const char *uri = req->uri;
    if (strncmp(uri, prefix, strlen(prefix)) != 0) return "";
    return uri + strlen(prefix);
}

static bool pathIs(const char *p, const char *name)
{
    size_t n = strlen(name);
    return strncmp(p, name, n) == 0 && (p[n] == '\0' || p[n] == '?');
}

// "splash/<n>[suffix]" -> slot 0..4 and the rest of the path, or -1
static int splashSlot(const char *p, const char **rest)
{
    if (strncmp(p, "splash/", 7) != 0) return -1;
    char c = p[7];
    if (c < '1' || c > '0' + hc::SPLASH_MAX) return -1;
    if (rest) *rest = p + 8;
    return c - '1';
}

static esp_err_t sendSplashRaw(httpd_req_t *req, int slot)
{
    if (!hc::splashValid(slot)) {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no image");
    }
    httpd_resp_set_type(req, "application/octet-stream");
    uint8_t *buf = (uint8_t *) malloc(4096);
    if (!buf) return httpd_resp_send_500(req);
    esp_err_t err = ESP_OK;
    for (size_t off = 0; off < hc::SPLASH_BYTES && err == ESP_OK; off += 4096) {
        size_t n = hc::SPLASH_BYTES - off < 4096 ? hc::SPLASH_BYTES - off : 4096;
        if (!hc::splashRead(slot, off, buf, n)) { err = ESP_FAIL; break; }
        err = httpd_resp_send_chunk(req, (const char *) buf, n);
    }
    free(buf);
    if (err == ESP_OK) err = httpd_resp_send_chunk(req, NULL, 0);
    return err;
}

static esp_err_t receiveSplash(httpd_req_t *req, int slot)
{
    if (!hc::splashSupported()) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "custom splash not supported on this flash");
    }
    if (req->content_len != hc::SPLASH_BYTES) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "expected 320x170 RGB565 (108800 bytes)");
    }
    uint8_t *buf = (uint8_t *) malloc(4096);
    if (!buf) return httpd_resp_send_500(req);
    if (!hc::splashBegin(slot)) {
        free(buf);
        return httpd_resp_send_500(req);
    }
    size_t got = 0;
    uint32_t crc = 0;
    bool ok = true;
    while (got < hc::SPLASH_BYTES) {
        size_t want = hc::SPLASH_BYTES - got < 4096 ? hc::SPLASH_BYTES - got : 4096;
        int r = httpd_req_recv(req, (char *) buf, want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) { ok = false; break; }
        if (!hc::splashWrite(slot, got, buf, (size_t) r, crc)) { ok = false; break; }
        got += (size_t) r;
    }
    free(buf);
    if (!ok || !hc::splashFinish(slot, crc)) {
        hc::splashDelete(slot);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "upload failed");
    }
    // first upload while still on the default splash: switch to rotation
    if (hc::splashMode() == hc::SPLASH_DEFAULT) {
        hc::splashSetMode(hc::SPLASH_ROTATE, hc::splashFixedSlot());
        Config::flush();
    }
    hc::splashRuntimeDirty(); // beta4: also on the running LCD
    ESP_LOGI(TAG, "splash image %d stored", slot + 1);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}


// beta6: user logos (LCD home box raw RGB565, web header image)
static esp_err_t sendLogo(httpd_req_t *req, int kind)
{
    size_t len = hc::logoLen(kind);
    if (!len) return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no custom logo");
    char mime[32] = "application/octet-stream";
    if (kind == hc::LOGO_HEADER || kind == hc::LOGO_SIDEBAR) hc::logoMime(kind, mime, sizeof(mime));
    httpd_resp_set_type(req, mime);
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    uint8_t *buf = (uint8_t *) malloc(2048);
    if (!buf) return httpd_resp_send_500(req);
    esp_err_t err = ESP_OK;
    for (size_t off = 0; off < len && err == ESP_OK; off += 2048) {
        size_t n = len - off < 2048 ? len - off : 2048;
        if (!hc::logoRead(kind, off, buf, n)) { err = ESP_FAIL; break; }
        err = httpd_resp_send_chunk(req, (const char *) buf, n);
    }
    free(buf);
    if (err == ESP_OK) err = httpd_resp_send_chunk(req, NULL, 0);
    return err;
}

static esp_err_t receiveLogo(httpd_req_t *req, int kind)
{
    if (!hc::splashSupported()) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "not supported on this flash");
    size_t len = req->content_len;
    char mime[16] = "";
    if (kind == hc::LOGO_HOME) {
        if (len != hc::LOGO_HOME_BYTES) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "expected 104x76 RGB565 (15808 bytes)");
    } else {
        if (len == 0 || len > hc::LOGO_HEADER_MAX) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "image must be 1..30000 bytes");
        char ct[48] = "";
        httpd_req_get_hdr_value_str(req, "Content-Type", ct, sizeof(ct));
        static const char *ok[] = {"image/png", "image/jpeg", "image/webp", "image/gif"};
        bool good = false;
        for (const char *m : ok) if (!strncmp(ct, m, strlen(m))) { snprintf(mime, sizeof(mime), "%s", m); good = true; }
        if (!good) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "PNG, JPEG, WebP or GIF only");
    }
    uint8_t *buf = (uint8_t *) heap_caps_malloc(len, MALLOC_CAP_SPIRAM);
    if (!buf) return httpd_resp_send_500(req);
    size_t got = 0;
    while (got < len) {
        int r = httpd_req_recv(req, (char *) buf + got, len - got > 2048 ? 2048 : len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) { heap_caps_free(buf); return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "upload interrupted"); }
        got += (size_t) r;
    }
    // a header logo must really be an image: check the magic bytes
    if (kind == hc::LOGO_HEADER || kind == hc::LOGO_SIDEBAR) {
        bool png = len > 8 && !memcmp(buf, "\x89PNG", 4), jpg = len > 3 && buf[0] == 0xff && buf[1] == 0xd8,
             webp = len > 12 && !memcmp(buf, "RIFF", 4) && !memcmp(buf + 8, "WEBP", 4), gif = len > 6 && !memcmp(buf, "GIF8", 4);
        if (!png && !jpg && !webp && !gif) { heap_caps_free(buf); return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "not an image file"); }
    }
    const char *err = nullptr;
    int rc = hc::logoSave(kind, buf, len, mime, &err);
    heap_caps_free(buf);
    if (rc != hc::LOGO_SAVE_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, err ? err : "save failed");
    }
    PSRAMAllocator allocator;
    JsonDocument doc(&allocator);
    doc["ok"] = true;
    hc::logoToJson(doc["logos"].to<JsonObject>());
    httpd_resp_set_type(req, "application/json");
    return sendJsonResponse(req, doc);
}


// rc8: Pools page presets (8 slots). Stored as a JSON string in config key hc_presets, so it is part of
// the settings backup. A preset holds pool details only: name, url, port, coin, protocol, tls.
// Wallet / worker (user) and passwords are never stored.
static const char *HC_PRESETS_DEFAULT =
    "[{\"name\":\"DirectPool BTC Solo\",\"url\":\"stratum.directpool.io\",\"port\":3338,\"coin\":\"BTC\",\"protocol\":0,\"tls\":false},"
    "{\"name\":\"DirectPool BCH Solo\",\"url\":\"stratum.directpool.io\",\"port\":3335,\"coin\":\"BCH\",\"protocol\":0,\"tls\":false},"
    "{\"name\":\"Mineshop BTC Solo\",\"url\":\"solo.mineshop.eu\",\"port\":3333,\"coin\":\"BTC\",\"protocol\":0,\"tls\":false},"
    "{\"name\":\"Mineshop BCH Solo\",\"url\":\"bch.solo.mineshop.eu\",\"port\":3333,\"coin\":\"BCH\",\"protocol\":0,\"tls\":false},"
    "{\"name\":\"AtlasPool BTC Solo\",\"url\":\"solo.atlaspool.io\",\"port\":3333,\"coin\":\"BTC\",\"protocol\":0,\"tls\":false},"
    "{\"name\":\"SoloPool.org BTC Solo\",\"url\":\"eu1.solopool.org\",\"port\":8005,\"coin\":\"BTC\",\"protocol\":0,\"tls\":false},"
    "{\"name\":\"FenixPool DGB Solo\",\"url\":\"fenixpool.com\",\"port\":6666,\"coin\":\"DGB\",\"protocol\":0,\"tls\":false},"
    "{\"name\":\"FenixPool BCH Solo\",\"url\":\"fenixpool.com\",\"port\":3333,\"coin\":\"BCH\",\"protocol\":0,\"tls\":false}]";

static esp_err_t sendPresets(httpd_req_t *req)
{
    PSRAMAllocator allocator;
    JsonDocument doc(&allocator);
    JsonDocument parsed(&allocator);
    char *saved = Config::cfgGetStrAlloc("hc_presets", "");
    bool custom = saved && saved[0] == '[';
    if (custom && deserializeJson(parsed, saved)) custom = false;
    if (custom && !(parsed.is<JsonArray>() && parsed.as<JsonArrayConst>().size() == 8)) custom = false;
    if (!custom) {
        parsed.clear();
        deserializeJson(parsed, HC_PRESETS_DEFAULT);
    }
    free(saved);
    doc["custom"] = custom;
    JsonArray out = doc["presets"].to<JsonArray>();
    for (JsonObjectConst pp : parsed.as<JsonArrayConst>()) {
        JsonObject o = out.add<JsonObject>();
        const char *url = pp["url"] | "";
        o["empty"] = !url[0];
        o["name"] = pp["name"] | "";
        o["url"] = url;
        o["port"] = pp["port"] | 0;
        o["coin"] = pp["coin"] | "Auto";
        o["protocol"] = (pp["protocol"] | 0) ? 1 : 0;
        o["tls"] = pp["tls"] | false;
    }
    httpd_resp_set_type(req, "application/json");
    return sendJsonResponse(req, doc);
}

esp_err_t GET_hc(httpd_req_t *req)
{
    ConGuard g(http_server, req);

    if (is_network_allowed(req) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Unauthorized");
    }
    httpd_resp_set_type(req, "application/json");
    if (set_cors_headers(req) != ESP_OK) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    const char *p = subPath(req);
    PSRAMAllocator allocator;
    JsonDocument doc(&allocator);

    const char *rest = nullptr;
    int spl = splashSlot(p, &rest);
    if (spl >= 0 && pathIs(rest, ".raw")) {
        return sendSplashRaw(req, spl);
    }

    if (pathIs(p, "logo/header")) return sendLogo(req, hc::LOGO_HEADER);
    if (pathIs(p, "logo/sidebar")) return sendLogo(req, hc::LOGO_SIDEBAR);
    if (pathIs(p, "logo/home.raw")) return sendLogo(req, hc::LOGO_HOME);

    if (pathIs(p, "presets")) {
        return sendPresets(req);
    } else if (pathIs(p, "blockswitch")) {
        // rc9: Block-Found Auto Pool Switch settings, state and log
        hc::bf::toJson(doc.to<JsonObject>());
    } else if (pathIs(p, "status")) {
        hc::statusToJson(doc["status"].to<JsonObject>());
    } else if (pathIs(p, "splash")) {
        hc::splashToJson(doc.to<JsonObject>());
        hc::lcdToJson(doc["lcd"].to<JsonObject>());
        hc::logoToJson(doc["logos"].to<JsonObject>());
    } else if (pathIs(p, "pools")) {
        hc::HcState st;
        hc::loadState(st);
        doc["enabled"] = st.enabled;
        doc["recheckMin"] = st.recheckMin;
        JsonArray slots = doc["slots"].to<JsonArray>();
        for (int i = 0; i < hc::NUM_SLOTS; i++) {
            hc::slotToJson(i, slots.add<JsonObject>(), false);
        }
        hc::profileToJson(st.base, doc["base"].to<JsonObject>());
        hc::statusToJson(doc["status"].to<JsonObject>());
    } else if (pathIs(p, "schedules")) {
        hc::HcState st;
        hc::loadState(st);
        JsonArray arr = doc["schedules"].to<JsonArray>();
        for (int i = 0; i < st.numSched; i++) {
            hc::scheduleToJson(st.sched[i], arr.add<JsonObject>());
        }
        doc["maxSchedules"] = hc::MAX_SCHEDULES;
        // item 12a (additive): hashing-profile / pause schedules
        JsonArray parr = doc["perfSchedules"].to<JsonArray>();
        for (int i = 0; i < st.numPerf; i++) hc::perfToJson(st.perf[i], parr.add<JsonObject>());
        doc["maxPerfSchedules"] = hc::MAX_PERF_SCHEDULES;
        hc::statusToJson(doc["status"].to<JsonObject>());
    } else if (pathIs(p, "best")) {
        hc::bestToJson(doc.to<JsonObject>());
    } else if (pathIs(p, "templates")) {
        // beta5: block template of every connection, decoded from the stratum coinbase
        hc::templatesToJson(doc.to<JsonObject>());
    } else if (pathIs(p, "alerts")) {
        char q[32] = "", v[12] = "";
        uint32_t since = 0;
        if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
            httpd_query_key_value(q, "since", v, sizeof(v)) == ESP_OK)
            since = (uint32_t) strtoul(v, nullptr, 10);
        hc::alertsToJson(doc.to<JsonObject>(), since);
    } else if (pathIs(p, "history")) {
        char q[32] = "", v[8] = "1h";
        if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) httpd_query_key_value(q, "range", v, sizeof(v));
        hc::histToJson(doc.to<JsonObject>(), v);
    } else if (pathIs(p, "v2")) {
        hc::v2SettingsToJson(doc.to<JsonObject>());
    } else if (pathIs(p, "ui")) {
        hc::histPrefsToJson(doc.to<JsonObject>());
    } else if (pathIs(p, "quiet")) {
        hc::quietToJson(doc.to<JsonObject>());
    } else if (pathIs(p, "mem")) {
        hc::memToJson(doc.to<JsonObject>());
    } else if (pathIs(p, "swarm")) {
        // rc.2 (item 8): Swarm list, groups and view stored on the device (key hc_swarm, part of the settings backup)
        char *s = Config::cfgGetStrAlloc("hc_swarm", "");
        JsonDocument sw(&allocator);
        if (s && s[0] && !deserializeJson(sw, s) && sw.is<JsonObject>()) doc["swarm"] = sw.as<JsonObjectConst>();
        else doc["swarm"] = nullptr;
        free(s);
    } else {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
    }
    return sendJsonResponse(req, doc);
}

esp_err_t POST_hc(httpd_req_t *req)
{
    ConGuard g(http_server, req);

    if (is_network_allowed(req) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Unauthorized");
    }
    if (set_cors_headers(req) != ESP_OK) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    const char *p = subPath(req);
    // beta5: chart legend / range preference is a harmless UI setting saved on every chip click:
    // no OTP prompt for it (everything else stays OTP protected)
    // rc.2: closing the LCD alert and saving the Swarm list / view are harmless UI actions: no OTP prompt either
    if (!pathIs(p, "ui") && !pathIs(p, "alerts/dismiss") && !pathIs(p, "swarm") && validateOTP(req) != ESP_OK) {
        return ESP_FAIL;
    }

    PSRAMAllocator allocator;
    JsonDocument doc(&allocator);
    JsonDocument resp(&allocator);

    {
        const char *rest = nullptr;
        int spl = splashSlot(p, &rest);
        if (spl >= 0 && pathIs(rest, "")) {
            return receiveSplash(req, spl);
        }
        if (spl >= 0 && pathIs(rest, "/delete")) {
            hc::splashDelete(spl);
            if (hc::splashCount() == 0) hc::splashSetMode(hc::SPLASH_DEFAULT, 0);
            hc::splashRuntimeDirty();
            Config::flush();
            resp["ok"] = true;
            httpd_resp_set_type(req, "application/json");
            return sendJsonResponse(req, resp);
        }
        if (pathIs(p, "logo/home")) return receiveLogo(req, hc::LOGO_HOME);
        if (pathIs(p, "logo/header")) return receiveLogo(req, hc::LOGO_HEADER);
        if (pathIs(p, "logo/sidebar")) return receiveLogo(req, hc::LOGO_SIDEBAR);
        if (pathIs(p, "logo/header/hide")) {
            // rc8: hide / show the header logo (query ?on=1 hides, ?on=0 shows). Stored in settings (backup).
            char q[24] = "", v[8] = "";
            int on = 1;
            if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK && httpd_query_key_value(q, "on", v, sizeof(v)) == ESP_OK) on = atoi(v) ? 1 : 0;
            Config::cfgSetU16("hc_hdrhide", on);
            if (!Config::flushAndWait(2000)) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "not saved");
            resp["ok"] = true;
            hc::logoToJson(resp["logos"].to<JsonObject>());
            httpd_resp_set_type(req, "application/json");
            return sendJsonResponse(req, resp);
        }
        if (pathIs(p, "logo/home/reset") || pathIs(p, "logo/header/reset") || pathIs(p, "logo/sidebar/reset")) {
            int k = pathIs(p, "logo/home/reset") ? hc::LOGO_HOME : (pathIs(p, "logo/sidebar/reset") ? hc::LOGO_SIDEBAR : hc::LOGO_HEADER);
            bool ok = hc::logoDelete(k);
            if (!ok) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "reset failed");
            resp["ok"] = true;
            hc::logoToJson(resp["logos"].to<JsonObject>());
            httpd_resp_set_type(req, "application/json");
            return sendJsonResponse(req, resp);
        }
        if (pathIs(p, "splash/apply")) {
            char q[24] = "", v[8] = "";
            int slot = -1;
            if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK && httpd_query_key_value(q, "slot", v, sizeof(v)) == ESP_OK)
                slot = atoi(v) - 1;
            hc::splashApply(slot);
            resp["ok"] = true;
            httpd_resp_set_type(req, "application/json");
            return sendJsonResponse(req, resp);
        }
        if (pathIs(p, "splash/reset")) {
            hc::splashResetAll();
            Config::flush();
            resp["ok"] = true;
            httpd_resp_set_type(req, "application/json");
            return sendJsonResponse(req, resp);
        }
    }

    // recovery: multi-pool manager off, hcukOS profile + schedules cleared, restart required
    if (pathIs(p, "recover")) {
        hc::recoveryClear(hc::SAFE_API);
        resp["ok"] = true;
        resp["restartRequired"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }

    if (pathIs(p, "best/reset-alltime")) {
        hc::bestReset(true);
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }
    if (pathIs(p, "best/reset-history")) {
        // alpha.3: the explicit FULL wipe of the period cards + daily history (all-time best kept); separate danger button
        hc::bestReset(false);
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }
    if (pathIs(p, "best/reset")) {
        hc::bestResetTop(); // alpha.3: Top Shares + session best only
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }
    if (pathIs(p, "best/clear-blocks")) {
        // v2.1: separate Clear Blocks Found (does NOT wipe best shares)
        hc::v2ClearBlocks();
        hc::v2FlushAndWait(2500);
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }

    // beta5: settings backup contains passwords: POST, so it is OTP protected like every change
    if (pathIs(p, "backup")) {
        hc::backupToJson(resp);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"hcukos-settings-backup.json\"");
        return sendJsonResponse(req, resp);
    }
    // v2: fake block (difficulty above a fake network difficulty) through the real alert path
    if (pathIs(p, "alerts/simulate-block")) {
        hc::v2SimulateBlock();
        resp["ok"] = true;
        resp["webhook"] = hc::alertHookGateText(hc::ALERT_POSSIBLE_BLOCK); // v2.0.0-alpha.3: say what the outbound side does
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }
    // rc.2 (item 9): close the latched LCD alert (POSSIBLE BLOCK! / NEW ALL-TIME BEST) from the web UI
    if (pathIs(p, "alerts/dismiss")) {
        hc::lcdAlertDismissRequest();
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }
    if (pathIs(p, "alerts/test")) {
        hc::alertTest();
        resp["ok"] = true;
        resp["webhook"] = hc::alertHookGateText(hc::ALERT_TEST);
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }

    esp_err_t err = getJsonData(req, doc);
    if (err != ESP_OK) {
        return err;
    }

    // v2: miner name, auto reboot, pool QR, LCD rotation, price currency
    if (pathIs(p, "v2")) {
        bool restart = false;
        if (!hc::v2SettingsFromJson(doc.as<JsonObjectConst>(), &restart))
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid settings");
        if (!Config::flushAndWait(2000)) return sendNotPersisted(req, resp);
        resp["ok"] = true;
        resp["restartRequired"] = restart;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }

    // rc.2 (item 8): Swarm list / groups / view
    if (pathIs(p, "swarm")) {
        if (!doc.is<JsonObject>()) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid swarm");
        size_t n = measureJson(doc);
        // 4 KB (~110 miners): keeps a settings backup that contains it well below the 16 KB request limit of restore
        if (n > 4096) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "swarm list too large");
        std::string out;
        serializeJson(doc, out);
        Config::cfgSetStr("hc_swarm", out.c_str());
        if (!Config::flushAndWait(2000)) return sendNotPersisted(req, resp);
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }

    if (pathIs(p, "best/block-status")) {
        uint32_t bts = doc["ts"] | 0u;
        uint32_t bh = doc["height"] | 0u;
        const char *stStr = doc["status"] | "pending";
        uint8_t st = !strcmp(stStr, "confirmed") ? 1 : (!strcmp(stStr, "orphaned") ? 2 : 0);
        bool ok = hc::v2SetBlockStatus(bts, bh, st);
        resp["ok"] = ok;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }

    // beta5: alert settings, quiet hours, chart preferences (stored on the device), restore
    if (pathIs(p, "alerts") || pathIs(p, "quiet") || pathIs(p, "ui")) {
        bool ok = pathIs(p, "alerts") ? hc::alertsConfigFromJson(doc.as<JsonObjectConst>())
                : pathIs(p, "quiet") ? hc::quietFromJson(doc.as<JsonObjectConst>())
                                     : hc::histPrefsFromJson(doc.as<JsonObjectConst>());
        if (!ok) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid settings");
        if (!Config::flushAndWait(2000)) return sendNotPersisted(req, resp);
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }
    if (pathIs(p, "blockswitch")) {
        // rc9: {slots:[{slot:1..6, enabled:bool, confirmations:1..100}]}
        if (!hc::bf::fromJson(doc.as<JsonObjectConst>())) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid block switch settings");
        if (!Config::flushAndWait(2000)) return sendNotPersisted(req, resp);
        hc::bf::toJson(resp.to<JsonObject>());
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }
    if (pathIs(p, "presets")) {
        // {presets:[{name,url,port,coin,protocol,tls} x8]} or {reset:true} for the defaults
        PSRAMAllocator al2;
        JsonDocument store(&al2);
        if (doc["reset"] | false) {
            Config::cfgSetStr("hc_presets", "");
        } else {
            JsonArrayConst in = doc["presets"].as<JsonArrayConst>();
            if (in.isNull() || in.size() != 8) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "presets must be a list of 8");
            JsonArray out = store.to<JsonArray>();
            for (JsonObjectConst p2 : in) {
                JsonObject o = out.add<JsonObject>();
                const char *url = p2["url"] | "";
                if (!url[0]) continue;
                int port = p2["port"] | 0;
                if (port < 1 || port > 65535 || strlen(url) > 96) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid preset url or port");
                const char *nm = p2["name"] | "";
                if (strlen(nm) > 32) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "preset name too long");
                o["name"] = nm;
                o["url"] = url;
                o["port"] = port;
                o["coin"] = p2["coin"] | "Auto";
                o["protocol"] = (p2["protocol"] | 0) ? 1 : 0;
                o["tls"] = p2["tls"] | false;
            }
            std::string txt;
            serializeJson(store, txt);
            if (txt.size() > 3000) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "presets too large");
            Config::cfgSetStr("hc_presets", txt.c_str());
        }
        if (!Config::flushAndWait(2000)) return sendNotPersisted(req, resp);
        return sendPresets(req);
    }
    if (pathIs(p, "restore")) {
        if (!(doc["hcukos"] == "settings-backup") || !doc["config"].is<JsonObjectConst>()) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "not an hcukOS settings backup");
        }
        int n = hc::restoreFromJson(doc["config"].as<JsonObjectConst>());
        ESP_LOGI(TAG, "settings restored (%d keys)", n);
        resp["ok"] = n > 0;
        resp["keys"] = n;
        resp["restartRequired"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }

    bool restartRequired = false;

    if (pathIs(p, "splash/mode")) {
        // boot splash: {mode, fixedSlot}; beta4 running LCD: {running: {mode, seconds, idleSeconds,
        // logoTile}}, hcukOS screen set on/off: {lcdScreens: bool} (takes effect after a restart)
        if (!doc["mode"].isNull()) {
            hc::splashSetMode(doc["mode"].as<int>(), (doc["fixedSlot"] | 1) - 1);
        }
        JsonVariantConst run = doc["running"];
        if (run.is<JsonObjectConst>()) {
            hc::splashSetRunning(run["mode"] | -1, run["seconds"] | 0, run["idleSeconds"] | 0,
                                 run["logoTile"].is<bool>() ? (run["logoTile"].as<bool>() ? 1 : 0) : -1);
        }
        if (doc["lcdScreens"].is<bool>()) {
            bool en = doc["lcdScreens"].as<bool>();
            if (en != hc::lcdScreensEnabled() || en) {
                hc::lcdSetScreensEnabled(en);
                resp["restartRequired"] = true;
            }
        }
        if (!Config::flushAndWait(2000)) return sendNotPersisted(req, resp);
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }

    if (pathIs(p, "pools")) {
        if (!doc["recheckMin"].isNull()) {
            hc::setRecheckMin(doc["recheckMin"].as<int>());
        }
        if (doc["enabled"].is<bool>()) {
            bool en = doc["enabled"].as<bool>();
            if (en != hc::isEnabled()) {
                hc::setEnabled(en);
                restartRequired = true;
            }
        }
        if (doc["slots"].is<JsonArrayConst>()) {
            for (JsonObjectConst s : doc["slots"].as<JsonArrayConst>()) {
                int slot = s["slot"].as<int>() - 1;
                if (slot >= 0 && slot < hc::NUM_SLOTS) {
                    hc::saveSlot(slot, s);
                }
            }
        }
        if (!doc["base"].isNull()) {
            hc::PoolProfile prof;
            if (!hc::parseProfile(doc["base"].as<JsonVariantConst>(), prof)) {
                return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid base profile");
            }
            hc::saveBase(prof);
        }
    } else if (pathIs(p, "schedules")) {
        if (!doc["schedules"].is<JsonArrayConst>()) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "schedules[] required");
        }
        static hc::ScheduleCfg tmp[hc::MAX_SCHEDULES];
        int n = 0;
        for (JsonVariantConst v : doc["schedules"].as<JsonArrayConst>()) {
            if (n >= hc::MAX_SCHEDULES) break;
            if (hc::parseSchedule(v, tmp[n])) n++;
        }
        hc::saveSchedules(tmp, n);
        if (doc["perfSchedules"].is<JsonArrayConst>()) { // item 12a: only replaced when sent
            static hc::PerfCfg ptmp[hc::MAX_PERF_SCHEDULES];
            int pn = 0;
            for (JsonVariantConst v : doc["perfSchedules"].as<JsonArrayConst>()) {
                if (pn >= hc::MAX_PERF_SCHEDULES) break;
                if (hc::parsePerf(v, ptmp[pn])) pn++;
            }
            hc::savePerf(ptmp, pn);
        }
    } else {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
    }

    if (!Config::flushAndWait(2000)) return sendNotPersisted(req, resp);
    hc::safeClear(); // the user saved hcukOS settings again: leave safe mode
    if (STRATUM_MANAGER && pathIs(p, "pools")) {
        STRATUM_MANAGER->loadSettings();
    }
    hc::serviceReload();
    ESP_LOGI(TAG, "HashChaser settings saved (%s)", p);

    resp["ok"] = true;
    resp["restartRequired"] = restartRequired;
    httpd_resp_set_type(req, "application/json");
    return sendJsonResponse(req, resp);
}
