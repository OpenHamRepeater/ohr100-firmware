/* CLI mode as it is today: the plain config commands. */
#pragma once

#include "console_session.hpp"

namespace console {

class ConfigCli final : public CliBackend {
public:
    std::string run(std::string_view line) override;
    std::string import_json(const std::string &json) override;
};

}  // namespace console
