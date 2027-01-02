/* Debugging aids: saving the core dump, and copying the log to SD or UDP. */
#pragma once

#include "command_registry.hpp"
#include "esp_err.h"

namespace diagnostics {

/* Start collecting log messages. Nothing is copied anywhere until a CLI command
 * asks for it. Call once, before the text interfaces start. */
esp_err_t start();

/* Register the "debug" CLI commands. */
bool register_cli_commands(nexus::CommandRegistry &registry);

}  // namespace diagnostics
