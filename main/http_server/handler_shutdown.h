#pragma once

#include "esp_http_server.h"

esp_err_t POST_shutdown(httpd_req_t *req);
esp_err_t POST_pause(httpd_req_t *req);
esp_err_t POST_resume(httpd_req_t *req);
