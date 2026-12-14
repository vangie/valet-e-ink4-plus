#pragma once
#include <cstdint>
using nvs_handle_t = uint32_t;
using esp_err_t = int;   // real nvs_flash.h brings esp_err.h; settings.h (2.0.90) names it
