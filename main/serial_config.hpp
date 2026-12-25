#pragma once

#include "esp_err.h"

namespace serial {

/* Accept config commands on the console UART. Type "help" for a list. */
esp_err_t start();

}  // namespace serial
