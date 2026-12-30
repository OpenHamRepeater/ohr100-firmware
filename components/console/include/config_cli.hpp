/* CLI mode's "config" commands, for the config store. */
#pragma once

#include "console_session.hpp"

namespace console {

/* Adds the config commands, and help lines for those the Session handles
 * itself (config import and exit). registry must outlive its handlers. */
bool register_cli_commands(nexus::CommandRegistry &registry);

class ConfigImport final : public ImportBackend {
public:
    std::string import_json(const std::string &json) override;
};

}  // namespace console
