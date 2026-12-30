#include "network.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cli_output.hpp"
#include "config_store.hpp"
#include "radio.hpp"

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

CommandResult status_command(nexus::InterfaceId, std::string_view args)
{
    bool json = false;
    if (!nexus::cli::parse_json_option(args, json)) {
        return invalid("Usage: wifi status [--json]");
    }

    const radio::Status current = radio::status();
    const auto configured_ssid = cfg::store().get_text(kSsid);
    const std::string connected_ssid = current.station_connected && configured_ssid
                                           ? *configured_ssid : "";
    const std::string mode = current.ap_enabled && current.station_enabled ? "AP + Station" :
                             current.ap_enabled ? "AP" :
                             current.station_enabled ? "Station" : "Off";
    if (json) {
        const std::string rssi = current.station_connected
                                     ? std::to_string(current.rssi) : "null";
        const std::string ssid = current.station_connected
                                     ? nexus::cli::json_quote(connected_ssid) : "null";
        return CommandResult::success(
            "{\"mode\":" + nexus::cli::json_quote(mode) +
            ",\"rssi\":" + rssi +
            ",\"connected_station_ssid\":" + ssid + "}\n");
    }

    return CommandResult::success(
        "Mode: " + mode + "\nRSSI: " +
        (current.station_connected ? std::to_string(current.rssi) + " dBm" : "Not connected") +
        "\nConnected Station SSID: " +
        (current.station_connected ? connected_ssid : "Not connected") + "\n");
}

CommandResult get_setting(nexus::InterfaceId, std::string_view args)
{
    // TODO create a special "all" setting name which gets all settings
    const std::string_view name = trim(args);
    if (name.empty() || name.find_first_of(" \t") != std::string_view::npos) {
        // TODO make this show all the available setting names
        return invalid("Usage: wifi get <setting>");
    }
    const WifiSetting *setting = find_setting(name);
    if (!setting) {
        // TODO refactor this "Unknown Wi-Fi setting: " error into a function and print all the supported settings after the unknown input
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
    const auto add = [&](std::string prefix, nexus::CliCommandHandler handler,
                         std::vector<std::string> usage = {}) {
        ok &= registry.add_cli(std::move(prefix), std::move(handler), std::move(usage)) ==
              nexus::CliRegisterError::None;
    };

    /* The general prefix provides help; the more specific prefixes below win
     * for get/set/reset because Nexus always picks the longest match. */
    add("wifi ", [&registry](nexus::InterfaceId, std::string_view args) {
        args = trim(args);
        if (!args.empty() && args != "help") {
            return invalid("Unknown Wi-Fi command; type wifi help");
        }
        return CommandResult::success(registry.cli_help("wifi"));
    }, {"wifi help"});
    add("wifi status", status_command, {"wifi status [--json]"});
    add("wifi get ", get_setting, {"wifi get <setting>"});
    add("wifi set ", set_setting, {"wifi set <setting> <value>"});
    add("wifi reset ", reset_setting, {"wifi reset <setting>"});
    /* The settings get, set and reset accept. */
    std::string settings = "wifi settings:";
    for (const WifiSetting &setting : kWifiSettings) {
        settings += " " + std::string(setting.name);
    }
    registry.add_cli_usage({std::move(settings)});
    return ok;
}

}  // namespace net
