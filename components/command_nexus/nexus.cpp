#include "nexus.hpp"

#include <mutex>

namespace nexus {

Nexus::Nexus(InterfaceId id, const CommandRegistry &registry, ExecutionLock &lock,
             Authorizer &authorizer, std::chrono::milliseconds busy_timeout)
    : id_(id), registry_(registry), lock_(lock), authorizer_(authorizer),
      busy_timeout_(busy_timeout)
{
}

CommandResult Nexus::submit(std::string_view input)
{
    /* Parsing touches nothing shared, so bad input never waits for the lock. */
    const auto parsed = parse_command(id_, input);
    if (!parsed) {
        return parsed.error();
    }

    if (!lock_.try_lock_for(busy_timeout_)) {
        return CommandResult::failure(ErrorCode::Busy, "Busy, try again");
    }
    const std::lock_guard guard(lock_, std::adopt_lock);

    const Command *command = registry_.find(parsed->id);
    if (!command) {
        return CommandResult::failure(ErrorCode::UnknownCommand, "Unknown command");
    }
    if (!authorizer_.may_run(id_, command->id)) {
        return CommandResult::failure(ErrorCode::NotAuthorized, "Not authorized");
    }
    if (command->get_target_interface) {
        const auto target = command->get_target_interface(parsed->arguments);
        if (target && *target != id_ &&
            !authorizer_.may_run(id_, kOtherInterfaceCommandId)) {
            return CommandResult::failure(ErrorCode::NotAuthorized,
                                          "Not authorized for another interface");
        }
    }
    return command->handler(id_, parsed->arguments);
}

CommandResult Nexus::submit_cli(std::string_view input,
                                const std::function<CommandResult()> &fallback)
{
    if (!is_text_interface(id_)) {
        return CommandResult::failure(ErrorCode::InvalidState,
                                      "CLI mode requires a text interface");
    }
    if (!lock_.try_lock_for(busy_timeout_)) {
        return CommandResult::failure(ErrorCode::Busy, "Busy, try again");
    }
    const std::lock_guard guard(lock_, std::adopt_lock);

    if (const auto match = registry_.find_cli(input)) {
        return match->command->handler(id_, match->arguments);
    }
    if (fallback) {
        return fallback();
    }
    return CommandResult::failure(ErrorCode::UnknownCommand, "Unknown CLI command");
}

CommandResult Nexus::run_locked(const std::function<CommandResult()> &work)
{
    if (!lock_.try_lock_for(busy_timeout_)) {
        return CommandResult::failure(ErrorCode::Busy, "Busy, try again");
    }
    const std::lock_guard guard(lock_, std::adopt_lock);
    return work();
}

}  // namespace nexus
