#pragma once

#include "ac_controller.hpp"
#include "code_log.hpp"
#include "esp_http_server.h"
#include "wifi_manager.hpp"

// Serves the web page and the data it shows:
//   GET /                    the page
//   GET /api/status          uptime, Wi-Fi, memory and AC settings
//   GET /api/codes?after=ID  received IR codes newer than ID
//   POST /api/ac             changes the AC settings (JSON, all fields required)
class WebServer {
public:
    WebServer(const WifiManager &wifi, const CodeLog &codes, AcController &ac)
        : wifi_(wifi), codes_(codes), ac_(ac)
    {
    }

    void start();

private:
    static esp_err_t handle_page(httpd_req_t *request);
    static esp_err_t handle_status(httpd_req_t *request);
    static esp_err_t handle_codes(httpd_req_t *request);
    static esp_err_t handle_set_ac(httpd_req_t *request);

    const WifiManager &wifi_;
    const CodeLog &codes_;
    AcController &ac_;
    httpd_handle_t server_ = nullptr;
};
