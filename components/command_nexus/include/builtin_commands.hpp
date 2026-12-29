/* The nexus's own commands. */
#pragma once

#include <functional>

#include "command_registry.hpp"

namespace nexus {

inline constexpr CommandId kHealthcheckCommandId = 100;
inline constexpr CommandId kCliModeCommandId = 110;     /* PROVISIONAL number */

/* Puts an interface in CLI mode. false if it has none. */
using EnterCli = std::function<bool(InterfaceId)>;

/* Adds healthcheck and the switch to CLI mode. */
bool register_builtin_commands(CommandRegistry &registry, EnterCli enter_cli);

}  // namespace nexus
