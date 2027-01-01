/*
 * The table of command IDs and their handlers.
 *
 * It does no locking of its own. Register built-in commands at startup; once
 * interfaces are running, only touch it while holding the execution mutex.
 */
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

/* CLI handlers receive the text following their registered prefix. */
using CliCommandHandler =
    std::function<CommandResult(InterfaceId interface_id, std::string_view args)>;

/* CliCommand::permission value meaning anyone may run the command. */
// TODO do we want to make this be a specific permission auto-assigned to nobody? granting access via null seems wrong
inline constexpr std::nullopt_t kAllAllowed = std::nullopt;

struct CliCommand {
    CliCommandHandler handler;
    std::vector<std::string> usage;  /* one line per form, starting with the command */
    std::optional<CommandId> permission;  /* empty: anyone may run it */
};

struct CliCommandMatch {
    const CliCommand *command;
    std::string_view arguments;
};

enum class RegisterError : uint8_t { None, BadId, NoHandler, Duplicate };
enum class CliRegisterError : uint8_t { None, InvalidPrefix, NoHandler, Duplicate };

class CommandRegistry {
public:
    /* Nothing changes unless this returns None. */
    RegisterError add(Command command);

    /* nullptr if unknown. Stays valid while other commands are added. */
    const Command *find(CommandId id) const;

    /* Registers a CLI prefix. Prefixes may overlap: find_cli selects the
     * longest match, so a specific command takes precedence over a general
     * one. Empty prefixes and line terminators are invalid. usage is what
     * help shows for this handler. Running it needs permission, or nothing if
     * that is empty. */
    CliRegisterError add_cli(std::string prefix, CliCommandHandler handler,
                             std::vector<std::string> usage = {},
                             std::optional<CommandId> permission = permission::kCliWrite);

    /* Usage lines for CLI commands handled without a registered prefix. */
    void add_cli_usage(std::vector<std::string> usage);

    /* All usage lines, or only those whose first word is topic, sorted, one
     * per line. Empty if none match. */
    std::string cli_help(std::string_view topic = {}) const;

    /* The returned handler remains valid while the registry is unchanged.
     * arguments is a view into input, with the matched prefix removed. */
    std::optional<CliCommandMatch> find_cli(std::string_view input) const;

private:
    std::map<CommandId, Command> commands_;
    std::map<std::string, CliCommand, std::less<>> cli_commands_;
    std::vector<std::string> other_usage_;
};

}  // namespace nexus
