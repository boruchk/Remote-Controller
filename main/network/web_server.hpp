#pragma once

#include "esp_http_server.h"

#include "ac_controller.hpp"
#include "ac_timer.hpp"
#include "button_store.hpp"
#include "code_log.hpp"
#include "google_home.hpp"
#include "wifi_manager.hpp"

// Serves the web page and the data it shows:
//   GET /                    the page
//   GET /api/status          uptime, Wi-Fi, memory, AC settings, timer and buttons
//   GET /api/codes?after=ID  received IR codes newer than ID
//   POST /api/ac             changes the AC settings (JSON, all fields required)
//   POST /api/timer          starts the timer {"turn_on", "minutes"}
//   DELETE /api/timer        cancels the timer
//   POST /api/buttons        saves a received code as a button {"code_id", "name"}
//   DELETE /api/buttons?id=N deletes a button
//   POST /api/buttons/press  sends a button {"id"}
class WebServer {
public:
    WebServer(const WifiManager &wifi, const CodeLog &codes, AcController &ac, AcTimer &timer,
              ButtonStore &buttons, const GoogleHome &google_home)
        : wifi_(wifi), codes_(codes), ac_(ac), timer_(timer), buttons_(buttons),
          google_home_(google_home)
    {
    }

    void start();

private:
    static esp_err_t handle_page(httpd_req_t *request);
    static esp_err_t handle_status(httpd_req_t *request);
    static esp_err_t handle_codes(httpd_req_t *request);
    static esp_err_t handle_set_ac(httpd_req_t *request);
    static esp_err_t handle_start_timer(httpd_req_t *request);
    static esp_err_t handle_cancel_timer(httpd_req_t *request);
    static esp_err_t handle_save_button(httpd_req_t *request);
    static esp_err_t handle_delete_button(httpd_req_t *request);
    static esp_err_t handle_press_button(httpd_req_t *request);

    const WifiManager &wifi_;
    const CodeLog &codes_;
    AcController &ac_;
    AcTimer &timer_;
    ButtonStore &buttons_;
    const GoogleHome &google_home_;
    httpd_handle_t server_ = nullptr;
};
