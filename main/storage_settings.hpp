#pragma once

#include <cstdint>

#include "esp_err.h"

namespace storage {

/* Config IDs for storage: block 300-399. */
inline constexpr uint16_t kSdLog = 300;

/* Register the settings and apply them. Call after sd::log_start(). */
esp_err_t start();

}  // namespace storage
