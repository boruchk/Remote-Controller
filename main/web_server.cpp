#include "web_server.hpp"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <string>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

namespace {

const char *TAG = "web";

using JsonPtr = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
using JsonText = std::unique_ptr<char, decltype(&cJSON_free)>;

JsonPtr make_object()
{
    return {cJSON_CreateObject(), &cJSON_Delete};
}

JsonText to_text(const JsonPtr &json)
{
    return {cJSON_PrintUnformatted(json.get()), &cJSON_free};
}

void set_json_headers(httpd_req_t *request)
{
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
}

uint32_t read_after_parameter(httpd_req_t *request)
{
    char query[32];
    char value[12];
    if (httpd_req_get_url_query_str(request, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "after", value, sizeof(value)) != ESP_OK) {
        return 0;
    }
    return strtoul(value, nullptr, 10);
}

const char *to_string(SignalCheck check)
{
    switch (check) {
    case SignalCheck::None: return "none";
    case SignalCheck::Seen: return "seen";
    case SignalCheck::Unclear: return "unclear";
    case SignalCheck::NotSeen: return "not_seen";
    }
    return "";
}

cJSON *ac_to_json(const AcController::Snapshot &ac)
{
    cJSON *json = cJSON_CreateObject();
    cJSON_AddBoolToObject(json, "known", ac.known);
    cJSON_AddBoolToObject(json, "power", ac.state.power);
    cJSON_AddStringToObject(json, "mode", to_string(ac.state.mode).data());
    cJSON_AddNumberToObject(json, "temperature", ac.state.temperature_f);
    cJSON_AddStringToObject(json, "fan", to_string(ac.state.fan).data());
    cJSON_AddNumberToObject(json, "timer_hours", ac.state.timer_hours);
    cJSON_AddStringToObject(json, "check", to_string(ac.check));
    return json;
}

std::optional<AcState> parse_ac(const char *text)
{
    const JsonPtr json(cJSON_Parse(text), &cJSON_Delete);
    const cJSON *power = cJSON_GetObjectItem(json.get(), "power");
    const cJSON *mode = cJSON_GetObjectItem(json.get(), "mode");
    const cJSON *temperature = cJSON_GetObjectItem(json.get(), "temperature");
    const cJSON *fan = cJSON_GetObjectItem(json.get(), "fan");
    if (!cJSON_IsBool(power) || !cJSON_IsString(mode) || !cJSON_IsNumber(temperature) ||
        !cJSON_IsString(fan)) {
        return std::nullopt;
    }

    const auto parsed_mode = parse_mode(mode->valuestring);
    const auto parsed_fan = parse_fan(fan->valuestring);
    if (!parsed_mode || !parsed_fan || temperature->valueint < islandaire::kMinTemperatureF ||
        temperature->valueint > islandaire::kMaxTemperatureF) {
        return std::nullopt;
    }
    return AcState{
        .power = static_cast<bool>(cJSON_IsTrue(power)),
        .mode = *parsed_mode,
        .temperature_f = temperature->valueint,
        .fan = *parsed_fan,
        .timer_hours = 0,
    };
}

// Other websites cannot send this content type here without permission, which
// stops them from controlling the AC through a visitor's browser.
bool is_json(httpd_req_t *request)
{
    char type[40];
    return httpd_req_get_hdr_value_str(request, "Content-Type", type, sizeof(type)) == ESP_OK &&
           strncmp(type, "application/json", strlen("application/json")) == 0;
}

std::optional<std::string> read_body(httpd_req_t *request)
{
    constexpr size_t kMaxBodySize = 256;
    if (request->content_len == 0 || request->content_len > kMaxBodySize) {
        return std::nullopt;
    }
    std::string body(request->content_len, '\0');
    size_t received = 0;
    while (received < body.size()) {
        const int result = httpd_req_recv(request, body.data() + received, body.size() - received);
        if (result <= 0) {
            return std::nullopt;
        }
        received += result;
    }
    return body;
}

JsonPtr code_to_json(const LoggedCode &code)
{
    auto json = make_object();
    cJSON_AddNumberToObject(json.get(), "id", code.id);
    cJSON_AddNumberToObject(json.get(), "age_s", (esp_timer_get_time() - code.received_us) / 1000000);
    cJSON_AddStringToObject(json.get(), "summary", code.message.summary.c_str());
    cJSON_AddStringToObject(json.get(), "ac_settings", code.message.ac_settings.c_str());
    cJSON_AddStringToObject(json.get(), "source_code", code.message.source_code.c_str());
    cJSON_AddBoolToObject(json.get(), "overflow", code.message.overflow);
    return json;
}

}  // namespace

void WebServer::start()
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 6144;
    config.lru_purge_enable = true;  // drop the oldest connection instead of refusing new ones
    ESP_ERROR_CHECK(httpd_start(&server_, &config));

    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = handle_page, .user_ctx = this},
        {.uri = "/api/status", .method = HTTP_GET, .handler = handle_status, .user_ctx = this},
        {.uri = "/api/codes", .method = HTTP_GET, .handler = handle_codes, .user_ctx = this},
        {.uri = "/api/ac", .method = HTTP_POST, .handler = handle_set_ac, .user_ctx = this},
    };
    for (const auto &route : routes) {
        ESP_ERROR_CHECK(httpd_register_uri_handler(server_, &route));
    }
    ESP_LOGI(TAG, "Web server started");
}

esp_err_t WebServer::handle_page(httpd_req_t *request)
{
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-cache");
    return httpd_resp_send(request, index_html_start, index_html_end - index_html_start);
}

esp_err_t WebServer::handle_status(httpd_req_t *request)
{
    const auto *self = static_cast<WebServer *>(request->user_ctx);

    const auto json = make_object();
    cJSON_AddStringToObject(json.get(), "version", esp_app_get_description()->version);
    cJSON_AddNumberToObject(json.get(), "uptime_s", esp_timer_get_time() / 1000000);
    cJSON_AddStringToObject(json.get(), "ip", self->wifi_.ip().c_str());
    cJSON_AddNumberToObject(json.get(), "rssi", self->wifi_.rssi());
    cJSON_AddNumberToObject(json.get(), "heap_free", heap_caps_get_free_size(MALLOC_CAP_8BIT));
    cJSON_AddNumberToObject(json.get(), "heap_min_free",
                            heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT));
    cJSON_AddItemToObject(json.get(), "ac", ac_to_json(self->ac_.snapshot()));

    const auto text = to_text(json);
    if (!text) {
        return httpd_resp_send_500(request);
    }
    set_json_headers(request);
    return httpd_resp_sendstr(request, text.get());
}

esp_err_t WebServer::handle_codes(httpd_req_t *request)
{
    const auto *self = static_cast<WebServer *>(request->user_ctx);
    uint32_t id = read_after_parameter(request);

    // Codes are sent one at a time so that only one is copied into memory at once.
    set_json_headers(request);
    esp_err_t result = httpd_resp_sendstr_chunk(request, "[");
    bool first = true;
    while (result == ESP_OK) {
        const auto code = self->codes_.next_after(id);
        if (!code) {
            break;
        }
        id = code->id;

        const auto text = to_text(code_to_json(*code));
        if (!text) {
            ESP_LOGE(TAG, "Out of memory while sending codes");
            return ESP_FAIL;
        }
        if (!first) {
            result = httpd_resp_sendstr_chunk(request, ",");
        }
        if (result == ESP_OK) {
            result = httpd_resp_sendstr_chunk(request, text.get());
        }
        first = false;
    }
    if (result == ESP_OK) {
        result = httpd_resp_sendstr_chunk(request, "]");
    }
    return result == ESP_OK ? httpd_resp_sendstr_chunk(request, nullptr) : result;
}

esp_err_t WebServer::handle_set_ac(httpd_req_t *request)
{
    auto *self = static_cast<WebServer *>(request->user_ctx);

    const auto body = is_json(request) ? read_body(request) : std::nullopt;
    const auto state = body ? parse_ac(body->c_str()) : std::nullopt;
    if (!state) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Invalid AC settings");
    }
    self->ac_.request(*state);

    const JsonPtr json(ac_to_json(self->ac_.snapshot()), &cJSON_Delete);
    const auto text = to_text(json);
    if (!text) {
        return httpd_resp_send_500(request);
    }
    set_json_headers(request);
    return httpd_resp_sendstr(request, text.get());
}
