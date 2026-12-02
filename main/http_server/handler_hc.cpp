// HashChaser beta1 - REST API: /api/v2/hc/{status,pools,schedules,best,best/reset}
// SPDX-License-Identifier: GPL-3.0-or-later
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"

#include "ArduinoJson.h"
#include "global_state.h"
#include "nvs_config.h"
#include "psram_allocator.h"
#include "../hashchaser/hc_config.h"
#include "../hashchaser/hc_service.h"
#include "../stratum/stratum_manager_hc.h"
#include "handler_hc.h"
#include "http_cors.h"
#include "http_utils.h"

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

    if (pathIs(p, "status")) {
        hc::statusToJson(doc["status"].to<JsonObject>());
    } else if (pathIs(p, "pools")) {
        hc::HcState st;
        hc::loadState(st);
        doc["enabled"] = st.enabled;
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
        hc::statusToJson(doc["status"].to<JsonObject>());
    } else if (pathIs(p, "best")) {
        hc::bestToJson(doc.to<JsonObject>());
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
    if (validateOTP(req) != ESP_OK) {
        return ESP_FAIL;
    }

    const char *p = subPath(req);
    PSRAMAllocator allocator;
    JsonDocument doc(&allocator);
    JsonDocument resp(&allocator);

    if (pathIs(p, "best/reset")) {
        hc::bestReset();
        resp["ok"] = true;
        httpd_resp_set_type(req, "application/json");
        return sendJsonResponse(req, resp);
    }

    esp_err_t err = getJsonData(req, doc);
    if (err != ESP_OK) {
        return err;
    }

    bool restartRequired = false;

    if (pathIs(p, "pools")) {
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
    } else {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
    }

    Config::flush();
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
