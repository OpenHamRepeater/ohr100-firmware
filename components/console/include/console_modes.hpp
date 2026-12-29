/* Shared by the transports. Each flag belongs to its interface's task. */
#pragma once

#include "interface_id.hpp"

namespace console {

/* id must be a valid interface. */
bool &cli_flag(nexus::InterfaceId id);

}  // namespace console
