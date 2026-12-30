/* The nexus's own commands. */
#pragma once

#include <functional>

#include "command_registry.hpp"

namespace nexus {

inline constexpr CommandId kHealthcheckCommandId = 100;
inline constexpr CommandId kCliModeCommandId = 111;

/* Puts an interface in CLI mode. false if it has none. */
using EnterCli = std::function<bool(InterfaceId)>;

/* Adds healthcheck, the switch to CLI mode and CLI mode's help. */
bool register_builtin_commands(CommandRegistry &registry, EnterCli enter_cli);

}  // namespace nexus
