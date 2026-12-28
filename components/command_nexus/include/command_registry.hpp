/*
 * The table of command IDs and their handlers.
 *
 * It does no locking of its own. Register built-in commands at startup; once
 * interfaces are running, only touch it while holding the execution mutex.
 */
#pragma once

#include <functional>
#include <map>
#include <string>
#include <string_view>

#include "command_parser.hpp"

namespace nexus {

/* Both get the same complete argument string. interface_id is the sender. */
using CommandHandler =
    std::function<CommandResult(InterfaceId interface_id, std::string_view args)>;
/* The interface the arguments name, or nothing if none is named, none applies
 * or none can be parsed. The nexus uses it to check permission, so the handler
 * must find its target with the same parsing function. */
using GetTargetInterface =
    std::function<std::optional<InterfaceId>(std::string_view args)>;

struct Command {
    CommandId id = 0;
    std::string name;
    CommandHandler handler;
    GetTargetInterface get_target_interface = {};  /* empty: never has a target */
};

enum class RegisterError : uint8_t { None, BadId, NoHandler, Duplicate };

class CommandRegistry {
public:
    /* Nothing changes unless this returns None. */
    RegisterError add(Command command);

    /* nullptr if unknown. Stays valid while other commands are added. */
    const Command *find(CommandId id) const;

private:
    std::map<CommandId, Command> commands_;
};

}  // namespace nexus
