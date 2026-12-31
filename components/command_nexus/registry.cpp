#include "command_registry.hpp"

#include <algorithm>

namespace nexus {

RegisterError CommandRegistry::add(Command command)
{
    if (command.id < kFirstOrdinaryCommandId || command.id > kMaxCommandId) {
        return RegisterError::BadId;
    }
    if (!command.handler) {
        return RegisterError::NoHandler;
    }
    const CommandId id = command.id;
    return commands_.try_emplace(id, std::move(command)).second ? RegisterError::None
                                                                : RegisterError::Duplicate;
}

const Command *CommandRegistry::find(CommandId id) const
{
    const auto it = commands_.find(id);
    return it == commands_.end() ? nullptr : &it->second;
}

CliRegisterError CommandRegistry::add_cli(std::string prefix, CliCommandHandler handler,
                                          std::vector<std::string> usage,
                                          std::optional<CommandId> permission)
{
    if (prefix.empty() || prefix.find_first_of("\r\n") != std::string::npos) {
        return CliRegisterError::InvalidPrefix;
    }
    if (!handler) {
        return CliRegisterError::NoHandler;
    }
    return cli_commands_
                   .try_emplace(std::move(prefix),
                                CliCommand{std::move(handler), std::move(usage),
                                           permission})
                   .second
               ? CliRegisterError::None
               : CliRegisterError::Duplicate;
}

void CommandRegistry::add_cli_usage(std::vector<std::string> usage)
{
    other_usage_.insert(other_usage_.end(), usage.begin(), usage.end());
}

std::string CommandRegistry::cli_help(std::string_view topic) const
{
    std::vector<std::string_view> lines(other_usage_.begin(), other_usage_.end());
    for (const auto &[prefix, command] : cli_commands_) {
        lines.insert(lines.end(), command.usage.begin(), command.usage.end());
    }
    std::sort(lines.begin(), lines.end());

    std::string help;
    for (const std::string_view line : lines) {
        if (topic.empty() || line.substr(0, line.find(' ')) == topic) {
            help += line;
            help += '\n';
        }
    }
    return help;
}

std::optional<CliCommandMatch> CommandRegistry::find_cli(std::string_view input) const
{
    const CliCommand *best = nullptr;
    std::size_t best_length = 0;
    for (const auto &[prefix, command] : cli_commands_) {
        if (prefix.size() > best_length && input.starts_with(prefix)) {
            best = &command;
            best_length = prefix.size();
        }
    }
    if (!best) {
        return std::nullopt;
    }
    return CliCommandMatch{best, input.substr(best_length)};
}

}  // namespace nexus
