/* Auth's command-mode commands. */
#pragma once

#include "auth.hpp"
#include "command_registry.hpp"

namespace auth {

/* PROVISIONAL numbers, for review: command_planning.csv does not assign them.
 * Permissions are saved by number, so settle these before storage lands. */
namespace command {
/* kLogin (101) and kLogout (102) are in auth.hpp. */
inline constexpr nexus::CommandId kCreateUser = 103;      /* user(2) [name as ASCII codes] */
inline constexpr nexus::CommandId kRemoveUser = 104;      /* user(2) */
inline constexpr nexus::CommandId kSetPassword = 105;     /* user(2) password */
inline constexpr nexus::CommandId kGrantCommand = 106;    /* command(3) user(2) */ // TODO swap order of command and user
inline constexpr nexus::CommandId kRevokeCommand = 107;   /* command(3) user(2) */ // TODO swap order of command and user
inline constexpr nexus::CommandId kSetIdleTimeout = 108;  /* tens of seconds(3) [interface] */
inline constexpr nexus::CommandId kGetIdleTimeout = 109;  /* [interface] */
}  // namespace command

/* Adds the commands. auth must outlive the
 * registry. False if any command number was already taken. */
bool register_commands(nexus::CommandRegistry &registry, Auth &auth);

}  // namespace auth
