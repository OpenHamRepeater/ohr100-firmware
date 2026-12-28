/* Auth's command-mode commands. */
#pragma once

#include "auth.hpp"
#include "command_registry.hpp"

namespace auth {

/* PROVISIONAL numbers, for review: command_planning.csv does not assign them.
 * Permissions are saved by number, so settle these before storage lands. */
namespace command {
inline constexpr nexus::CommandId kLogin = 101;           /* user(2) password */
inline constexpr nexus::CommandId kLogout = 102;
inline constexpr nexus::CommandId kCreateUser = 103;      /* user(2) [name as ASCII codes] */
inline constexpr nexus::CommandId kRemoveUser = 104;      /* user(2) */
inline constexpr nexus::CommandId kSetPassword = 105;     /* user(2) password */
inline constexpr nexus::CommandId kGrantCommand = 106;    /* command(3) user(2) */
inline constexpr nexus::CommandId kRevokeCommand = 107;   /* command(3) user(2) */
inline constexpr nexus::CommandId kCanRun = 108;          /* command(3) */ // TODO does this need to be a command? This probably leaks too much information and could be used to enumerate permissions
inline constexpr nexus::CommandId kSetIdleTimeout = 109;  /* tens of seconds(3) [interface] */
inline constexpr nexus::CommandId kGetIdleTimeout = 110;  /* [interface] */
}  // namespace command

/* Adds the commands and lets nobody log in and out. auth must outlive the
 * registry. False if any command number was already taken. */
bool register_commands(nexus::CommandRegistry &registry, Auth &auth);

}  // namespace auth
