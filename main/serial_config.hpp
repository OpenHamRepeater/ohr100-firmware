#pragma once

#include "esp_err.h"
#include "nexus.hpp"

namespace serial {

/* The console UART. It starts in command mode, sending lines to console. In
 * CLI mode it takes config commands instead; "exit" returns. console must live
 * for the life of the program. */
esp_err_t start(nexus::Nexus &console);

/* Switch to CLI mode. Call only while the console is running a command. */
void enter_cli();

}  // namespace serial
