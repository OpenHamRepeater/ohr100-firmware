#include "network.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

#include "config_store.hpp"

namespace net {
namespace {

using nexus::CommandResult;
using nexus::ErrorCode;

struct WifiSetting {
    std::string_view name;
    std::string_view config_name;
};

constexpr WifiSetting kWifiSettings[] = {
    {"ssid", kSsid},
    {"password", kPassword},
    {"channel", kChannel},
    {"ap_password", kApPassword},
    {"ap_mode", kApMode},
};

// TODO move this to a common/shared/util location
std::string_view trim(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

const WifiSetting *find_setting(std::string_view name)
{
    for (const WifiSetting &setting : kWifiSettings) {
        if (setting.name == name) {
            return &setting;
        }
    }
    return nullptr;
}

CommandResult invalid(std::string message)
{
    return CommandResult::failure(ErrorCode::InvalidArgument, std::move(message));
}

CommandResult help(nexus::InterfaceId, std::string_view args)
{
    args = trim(args);
    if (!args.empty() && args != "help") {
        return invalid("Unknown Wi-Fi command; type wifi help");
    }
    return CommandResult::success(
        "Commands: wifi get <setting> | wifi set <setting> <value> | "
        "wifi reset <setting>\n");
}

CommandResult get_setting(nexus::InterfaceId, std::string_view args)
{
    const std::string_view name = trim(args);
    if (name.empty() || name.find_first_of(" \t") != std::string_view::npos) {
        // TODO make this show all the available setting names
        return invalid("Usage: wifi get <setting>");
    }
    // TODO create a special "all" setting name which gets all settings
    const WifiSetting *setting = find_setting(name);
    if (!setting) {
        return invalid("Unknown Wi-Fi setting: " + std::string(name));
    }
    const auto value = cfg::store().get_text(setting->config_name);
    if (!value) {
        return invalid(value.error().message);
    }
    return CommandResult::success("OK " + *value + "\n");
}

CommandResult set_setting(nexus::InterfaceId, std::string_view args)
{
    const std::size_t separator = args.find_first_of(" \t");
    if (separator == std::string_view::npos) {
        return invalid("Usage: wifi set <setting> <value>");
    }
    const std::string_view name = args.substr(0, separator);
    std::string_view value = args.substr(separator + 1);
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
        value.remove_prefix(1);
    }
    if (name.empty() || value.empty()) {
        return invalid("Usage: wifi set <setting> <value>");
    }
    const WifiSetting *setting = find_setting(name);
    if (!setting) {
        return invalid("Unknown Wi-Fi setting: " + std::string(name));
    }
    const auto result = cfg::store().set_text(setting->config_name, value);
    if (!result) {
        return invalid(result.error().message);
    }
    return CommandResult::success("OK\n");
}

CommandResult reset_setting(nexus::InterfaceId, std::string_view args)
{
    const std::string_view name = trim(args);
    if (name.empty() || name.find_first_of(" \t") != std::string_view::npos) {
        return invalid("Usage: wifi reset <setting>");
    }
    const WifiSetting *setting = find_setting(name);
    if (!setting) {
        return invalid("Unknown Wi-Fi setting: " + std::string(name));
    }
    const auto result = cfg::store().reset(setting->config_name);
    if (!result) {
        return invalid(result.error().message);
    }
    return CommandResult::success("OK\n");
}

}  // namespace

bool register_cli_commands(nexus::CommandRegistry &registry)
{
    bool ok = true;
    const auto add = [&](std::string prefix, nexus::CliCommandHandler handler) {
        ok &= registry.add_cli(std::move(prefix), std::move(handler)) ==
              nexus::CliRegisterError::None;
    };

    /* The general prefix provides help; the more specific prefixes below win
     * for get/set/reset because Nexus always picks the longest match. */
    add("wifi ", help);
    add("wifi get ", get_setting);
    add("wifi set ", set_setting);
    add("wifi reset ", reset_setting);
    return ok;
}

}  // namespace net
