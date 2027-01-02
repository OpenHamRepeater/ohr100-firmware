/* The device's text interfaces: the console UART and Telnet. */
#pragma once

#include <functional>

#include "esp_err.h"
#include "nexus.hpp"

namespace console {

/* Switch a text interface to CLI mode; false for any other. Call only while
 * that interface is running a command. */
bool enter_cli(nexus::InterfaceId id);

/* Add help lines for CLI mode's config commands and exit. */
void add_cli_usage(nexus::CommandRegistry &registry);

/* Add the uart settings (baud rate and so on). Call at startup before other
 * tasks use the store, and before start_uart(). */
void add_uart_settings();

/* The console UART, interface 4. nexus must live for the life of the program. */
esp_err_t start_uart(nexus::Nexus &nexus);

/* Add the telnet settings. Call at startup before other tasks use the store. */
void add_telnet_settings();

/* Ends an interface's login. Called with the execution lock held. */
using EndSession = std::function<void(nexus::InterfaceId)>;

/* Serve telnet.count ports from telnet.port as interfaces 5 and up, following
 * changes to those settings. The arguments must live for the life of the
 * program. Call after networking has started. */
esp_err_t start_telnet(const nexus::CommandRegistry &registry, nexus::ExecutionLock &lock,
                       nexus::Authorizer &authorizer, EndSession end_session);

}  // namespace console
