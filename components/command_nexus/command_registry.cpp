#include "command_registry.hpp"

#include <algorithm>
#include <utility>

namespace nexus {

esp_err_t CommandRegistry::add_command(CommandRegistration registration)
{
    if (registration.id == kAuthWildcardCommandId ||
        registration.id > kMaxCommandId ||
        registration.name.empty() ||
        !registration.handler) {
        return ESP_ERR_INVALID_ARG;
    }

    std::scoped_lock lock(mutex_);
    const auto duplicate = std::ranges::find(commands_, registration.id,
                                             &CommandRegistration::id);
    if (duplicate != commands_.end()) {
        return ESP_ERR_INVALID_STATE;
    }

    commands_.push_back(std::move(registration));
    return ESP_OK;
}

esp_err_t CommandRegistry::add_cli_command(CliRegistration registration)
{
    if (registration.prefix.empty() ||
        registration.name.empty() ||
        registration.permission_id == kAuthWildcardCommandId ||
        registration.permission_id > kMaxCommandId ||
        !registration.handler) {
        return ESP_ERR_INVALID_ARG;
    }

    std::scoped_lock lock(mutex_);
    const auto duplicate = std::ranges::find(cli_commands_, registration.prefix,
                                             &CliRegistration::prefix);
    if (duplicate != cli_commands_.end()) {
        return ESP_ERR_INVALID_STATE;
    }

    /* Overlapping prefixes are allowed; dispatch chooses the longest match. */
    cli_commands_.push_back(std::move(registration));
    return ESP_OK;
}

std::optional<CommandRegistration> CommandRegistry::find_command(CommandId id) const
{
    std::scoped_lock lock(mutex_);
    const auto found = std::ranges::find(commands_, id, &CommandRegistration::id);
    return found == commands_.end()
        ? std::nullopt
        : std::optional<CommandRegistration>{*found};
}

std::optional<CliMatch> CommandRegistry::find_cli_command(std::string_view input) const
{
    std::scoped_lock lock(mutex_);
    const CliRegistration *best = nullptr;
    for (const CliRegistration &candidate : cli_commands_) {
        if (input.starts_with(candidate.prefix) &&
            (!best || candidate.prefix.size() > best->prefix.size())) {
            best = &candidate;
        }
    }
    if (!best) {
        return std::nullopt;
    }

    return CliMatch{
        .name = best->name,
        .permission_id = best->permission_id,
        .handler = best->handler,
        .arguments = std::string(input.substr(best->prefix.size())),
    };
}

esp_err_t CommandRegistry::validate() const
{
    std::scoped_lock lock(mutex_);
    for (const CommandRegistration &entry : commands_) {
        if (entry.id == kAuthWildcardCommandId || entry.id > kMaxCommandId ||
            entry.name.empty() || !entry.handler) {
            return ESP_ERR_INVALID_ARG;
        }
    }
    for (const CliRegistration &entry : cli_commands_) {
        if (entry.prefix.empty() || entry.name.empty() ||
            entry.permission_id == kAuthWildcardCommandId ||
            entry.permission_id > kMaxCommandId || !entry.handler) {
            return ESP_ERR_INVALID_ARG;
        }
    }
    return ESP_OK;
}

}  // namespace nexus
