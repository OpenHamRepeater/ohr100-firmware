/* Copies log messages to the SD card and over UDP. Settings are held in RAM
 * only, so a restart turns both off. Safe to call from any task. */
#pragma once

#include <cstdint>
#include <string_view>

#include "esp_err.h"

namespace diagnostics {

/* Append to this file on the SD card; an empty path stops. Fails, changing
 * nothing, if the file cannot be opened. */
esp_err_t set_disk_log(std::string_view path);

/* Send to this host name or IPv4 address. A name is looked up in the
 * background. An empty host or a port of 0 stops. */
esp_err_t set_udp_log(std::string_view host, uint16_t port);

}  // namespace diagnostics
