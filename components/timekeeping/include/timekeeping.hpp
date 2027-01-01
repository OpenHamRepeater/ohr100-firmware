/* The system clock: NTP synchronisation and the "time" commands. */
#pragma once

#include <ctime>
#include <optional>

#include "command_registry.hpp"
#include "esp_err.h"

namespace timekeeping {

inline constexpr const char *kNtpServer = "time.ntp_server";    /* host name or IPv4 address; empty for none */

/*
 * Add the settings, and keep the system time (UTC) synced: when the server is
 * set, when an address is obtained, and hourly. Call after net::start().
 */
esp_err_t start();

/* Register the time CLI-mode commands before text interfaces start. */
bool register_cli_commands(nexus::CommandRegistry &registry);

/* When the time was last set from a server, if it has been since boot. */
std::optional<std::time_t> last_sync();

}  // namespace timekeeping
