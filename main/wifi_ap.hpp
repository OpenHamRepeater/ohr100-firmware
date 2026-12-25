#pragma once

#include "esp_err.h"

namespace wifi {

/* Register the Wi-Fi settings and start the access point. */
esp_err_t start_ap();

}  // namespace wifi
