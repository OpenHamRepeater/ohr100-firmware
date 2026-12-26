#pragma once

#include "esp_err.h"

namespace web {

/* Start the HTTP server. The network stack must already be up. */
esp_err_t start();

}  // namespace web
