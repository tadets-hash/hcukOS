#include "../hashchaser/hc_service.h"
#include "esp_http_server.h"
#include "esp_log.h"

#include "global_state.h"
#include "http_cors.h"
#include "http_utils.h"
#include "nvs_config.h"

static const char *TAG = "http_restart";

extern bool enter_recovery;

esp_err_t POST_restart(httpd_req_t *req)
{
    // close connection when out of scope
    ConGuard g(http_server, req);

    if (is_network_allowed(req) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Unauthorized");
    }
/*
    // disable OTP when in recovery mode
    if (!enter_recovery && validateOTP(req) != ESP_OK) {
        return ESP_FAIL;
    }
*/
    ESP_LOGI(TAG, "Restarting System because of API Request");

    // hcukOS v2: best shares + long history to flash first
    if (!hc::serviceFlushAll(3000)) ESP_LOGW(TAG, "restarting anyway: history flush did not finish");

    // Make sure in-memory settings (pool names, coin, …) have actually hit NVS
    // before we reboot. Config::flush() only signals a task with a 100 ms batch delay.
    if (!Config::flushAndWait(2000)) {
        ESP_LOGW(TAG, "restarting anyway: config flush did not finish");
    }

    // Send HTTP response before restarting
    const char *resp_str = "System will restart shortly.";
    httpd_resp_send(req, resp_str, HTTPD_RESP_USE_STRLEN);

    // Delay to ensure the response is sent
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Restart the system
    POWER_MANAGEMENT_MODULE.restart();

    // unreachable
    return ESP_OK;
}
