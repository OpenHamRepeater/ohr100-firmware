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

}  // namespace nexus
