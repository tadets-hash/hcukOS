#include "esp_http_server.h"
#include "esp_log.h"

#include "global_state.h"
#include "http_cors.h"
#include "http_utils.h"
#include "ui_ipc.h"
#include "hashchaser/hc_v2fw.h"

static const char *TAG = "http_shutdown";

extern bool enter_recovery;

esp_err_t POST_shutdown(httpd_req_t *req)
{
    // close connection when out of scope
    ConGuard g(http_server, req);

    if (is_network_allowed(req) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Unauthorized");
    }
/*
    if (validateOTP(req) != ESP_OK) {
        return ESP_FAIL;
    }
*/
    ESP_LOGI(TAG, "Shutting down System because of API Request");

    // Send HTTP response before shutting down
    const char *resp_str = "System will shutdown shortly.";
    httpd_resp_send(req, resp_str, HTTPD_RESP_USE_STRLEN);

    // Delay to ensure the response is sent
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Shutdown the system
    POWER_MANAGEMENT_MODULE.shutdown();

    // unreachable
    return ESP_OK;
}

// hcukOS v2.1.0-rc4 (cherry-picked from NerdOS 2.0.0 / Bitaxe API):
// POST /api/system/pause — cuts ASIC power/clocks & disconnects pools cleanly while keeping Web UI & API alive.
esp_err_t POST_pause(httpd_req_t *req)
{
    ConGuard g(http_server, req);

    if (is_network_allowed(req) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Unauthorized");
    }

    if (set_cors_headers(req) != ESP_OK) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    bool newlyPaused = hc::v2ApiPause();
    httpd_resp_set_type(req, "application/json");
    const char *resp = newlyPaused
        ? "{\"status\":\"paused\",\"paused\":true}"
        : "{\"status\":\"paused\",\"paused\":true,\"alreadyPaused\":true}";
    return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
}

// POST /api/system/resume — cleanly restores ASIC power/clocks and reconnects pools.
esp_err_t POST_resume(httpd_req_t *req)
{
    ConGuard g(http_server, req);

    if (is_network_allowed(req) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Unauthorized");
    }

    if (set_cors_headers(req) != ESP_OK) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    bool needRestart = hc::v2ApiResume();
    httpd_resp_set_type(req, "application/json");
    if (!needRestart) {
        return httpd_resp_send(req, "{\"status\":\"running\",\"paused\":false}", HTTPD_RESP_USE_STRLEN);
    }

    httpd_resp_send(req, "{\"status\":\"resuming\",\"paused\":false,\"restarting\":true}", HTTPD_RESP_USE_STRLEN);
    vTaskDelay(pdMS_TO_TICKS(500));
    POWER_MANAGEMENT_MODULE.restart();
    return ESP_OK;
}
