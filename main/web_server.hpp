#pragma once

#include "code_log.hpp"
#include "esp_http_server.h"
#include "wifi_manager.hpp"

// Serves the web page and the data it shows:
//   GET /                    the page
//   GET /api/status          uptime, Wi-Fi and memory
//   GET /api/codes?after=ID  received IR codes newer than ID
class WebServer {
public:
    WebServer(const WifiManager &wifi, const CodeLog &codes) : wifi_(wifi), codes_(codes) {}

    void start();

private:
    static esp_err_t handle_page(httpd_req_t *request);
    static esp_err_t handle_status(httpd_req_t *request);
    static esp_err_t handle_codes(httpd_req_t *request);

    const WifiManager &wifi_;
    const CodeLog &codes_;
    httpd_handle_t server_ = nullptr;
};
