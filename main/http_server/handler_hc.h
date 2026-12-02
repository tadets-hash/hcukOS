#pragma once
#include "esp_http_server.h"

esp_err_t GET_hc(httpd_req_t *req);
esp_err_t POST_hc(httpd_req_t *req);
