#pragma once

#include <string_view>

#include "esp_err.h"

namespace diagnostics {

/* Copy the whole coredump partition to a file on the SD card, replacing it.
 * ESP_ERR_NOT_FOUND if no core dump is stored, ESP_ERR_NOT_SUPPORTED if there
 * is no partition for one, ESP_ERR_INVALID_STATE if no card is mounted. */
esp_err_t save_coredump(std::string_view path);

}  // namespace diagnostics
