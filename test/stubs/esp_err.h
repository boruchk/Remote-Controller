#pragma once
#include <cstdlib>
using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
#define ESP_ERROR_CHECK(x) do { if ((x) != ESP_OK) std::abort(); } while (0)
#define ESP_ERROR_CHECK_WITHOUT_ABORT(x) ((void)(x))
