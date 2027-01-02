/* The console UART's line settings, module "uart" in the config store. */
#pragma once

#include <functional>

namespace console {

/* Add the settings, calling on_change in the writer's task after any changes.
 * Call at startup before other tasks use the store. */
void add_uart_module(std::function<void()> on_change);

}  // namespace console
