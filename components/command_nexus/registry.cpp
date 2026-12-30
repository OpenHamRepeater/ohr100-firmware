#include "command_registry.hpp"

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

CliRegisterError CommandRegistry::add_cli(std::string prefix, CliCommandHandler handler)
{
    if (prefix.empty() || prefix.find_first_of("\r\n") != std::string::npos) {
        return CliRegisterError::InvalidPrefix;
    }
    if (!handler) {
        return CliRegisterError::NoHandler;
    }
    return cli_commands_.try_emplace(std::move(prefix), CliCommand{std::move(handler)}).second
               ? CliRegisterError::None
               : CliRegisterError::Duplicate;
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
