#include <cstddef>
#include <ctime>
#include <string>

#include "cli_output.hpp"
#include "timekeeping.hpp"

namespace timekeeping {
namespace {

using nexus::CommandResult;

std::string utc_text(std::time_t time)
{
    std::tm parts = {};
    gmtime_r(&time, &parts);
    char text[32];
    const size_t length = std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S UTC", &parts);
    return std::string(text, length);
}

CommandResult time_status_command(nexus::InterfaceId, std::string_view args)
{
    const auto json_option = nexus::cli::parse_json_option(args);
    if (!json_option) {
        return CommandResult::failure(nexus::ErrorCode::InvalidArgument,
                                      "Usage: time status [--json]");
    }
    const bool json = *json_option;

    const std::string now = utc_text(std::time(nullptr));
    const auto synced = last_sync();
    const std::string last = synced ? utc_text(*synced) : "";
    if (json) {
        return CommandResult::success(
            "{\"current_time\":" + nexus::cli::json_quote(now) +
            ",\"last_ntp_sync\":" + (synced ? nexus::cli::json_quote(last) : "null") + "}\n");
    }
    return CommandResult::success("Current time: " + now + "\nLast NTP sync: " +
                                  (synced ? last : "never") + "\n");
}

}  // namespace

bool register_cli_commands(nexus::CommandRegistry &registry)
{
    return registry.add_cli("time status", time_status_command, {"time status [--json]"},
                            nexus::permission::kCliRead) == nexus::CliRegisterError::None;
}

}  // namespace timekeeping
