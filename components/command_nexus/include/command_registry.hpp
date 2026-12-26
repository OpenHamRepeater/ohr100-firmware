#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "command_types.hpp"
#include "esp_err.h"

namespace nexus {

struct CommandRegistration {
    CommandId id = 0;
    std::string name;
    CommandHandler handler;
};

struct CliRegistration {
    std::string prefix;
    std::string name;
    /* CLI commands use an ordinary numeric command permission ID. */
    CommandId permission_id = 0;
    CommandHandler handler;
};

struct CliMatch {
    std::string name;
    CommandId permission_id = 0;
    CommandHandler handler;
    std::string arguments;
};

class CommandRegistry {
public:
    /* Register during startup, before interfaces accept input. */
    esp_err_t add_command(CommandRegistration registration);
    esp_err_t add_cli_command(CliRegistration registration);

    [[nodiscard]] std::optional<CommandRegistration> find_command(CommandId id) const;
    [[nodiscard]] std::optional<CliMatch> find_cli_command(std::string_view input) const;

    /* Call once after registration to validate all entries. */
    [[nodiscard]] esp_err_t validate() const;

private:
    mutable std::mutex mutex_;
    std::vector<CommandRegistration> commands_;
    std::vector<CliRegistration> cli_commands_;
};

}  // namespace nexus
