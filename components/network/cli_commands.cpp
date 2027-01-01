#include "network.hpp"

#include <cstddef>
#include <string>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "cli_output.hpp"
#include "config_store.hpp"
#include "radio.hpp"
#include "timekeeping.hpp"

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
    {"ap_password", kApPassword},
    {"ap_mode", kApMode},
    {"ip", kIp},
    {"netmask", kNetmask},
    {"gateway", kGateway},
    {"dns", kDns},
};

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

CommandResult unknown_setting_error(std::string_view name)
{
    std::string msg = "Unknown Wi-Fi setting: " + std::string(name) + ". Available settings:";
    for (const WifiSetting &setting : kWifiSettings) {
        msg += " " + std::string(setting.name);
    }
    return invalid(std::move(msg));
}

CommandResult show_all_settings()
{
    std::string result;
    for (const WifiSetting &setting : kWifiSettings) {
        const auto value = cfg::store().get_text(setting.config_name);
        if (value) {
            result += std::string(setting.name) + "=" + *value + "\n";
        } else {
            result += std::string(setting.name) + "=<unset>\n";
        }
    }
    return CommandResult::success(result);
}

CommandResult status_command(nexus::InterfaceId, std::string_view args)
{
    const auto json_option = nexus::cli::parse_json_option(args);
    if (!json_option) {
        return invalid("Usage: wifi status [--json]");
    }
    const bool json = *json_option;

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

/* Empty values are reported as "none", or null in JSON. */
std::string text_or_none(const std::string &value)
{
    return value.empty() ? "none" : value;
}

std::string json_or_null(const std::string &value)
{
    return value.empty() ? "null" : nexus::cli::json_quote(value);
}

CommandResult network_status_command(nexus::InterfaceId, std::string_view args)
{
    const auto json_option = nexus::cli::parse_json_option(args);
    if (!json_option) {
        return invalid("Usage: network status [--json]");
    }
    const bool json = *json_option;

    const std::string ip = radio::station_address();
    /* Wi-Fi is the only way to be connected until Ethernet is added. */
    const std::string mode = ip.empty() ? "" : "wifi";
    const std::string dns = ip.empty() ? "" : radio::dns_address();
    const std::string ntp = cfg::store().get_text(timekeeping::kNtpServer).value_or("");
    /* What the interface has, which under DHCP is not the setting. */
    const int prefix = ip.empty() ? 0 : radio::station_prefix();
    if (json) {
        return CommandResult::success(
            "{\"connection_mode\":" + json_or_null(mode) + ",\"ip\":" + json_or_null(ip) +
            ",\"netmask\":" + (ip.empty() ? "null" : std::to_string(prefix)) +
            ",\"dns_server\":" + json_or_null(dns) + ",\"ntp_server\":" + json_or_null(ntp) +
            "}\n");
    }
    const std::string address = ip.empty() ? "none" : ip + "/" + std::to_string(prefix);
    return CommandResult::success(
        "Connection mode: " + text_or_none(mode) + "\nIP address: " + address +
        "\nDNS server: " + text_or_none(dns) + "\nNTP server: " + text_or_none(ntp) + "\n");
}

CommandResult get_setting(nexus::InterfaceId, std::string_view args)
{
    const std::string_view name = nexus::cli::trim(args);
    if (name.empty() || name.find_first_of(" \t") != std::string_view::npos) {
        std::string msg = "Usage: wifi get <setting>\nAvailable settings:";
        for (const WifiSetting &setting : kWifiSettings) {
            msg += " " + std::string(setting.name);
        }
        msg += " all";
        return invalid(std::move(msg));
    }
    if (name == "all") {
        return show_all_settings();
    }
    const WifiSetting *setting = find_setting(name);
    if (!setting) {
        return unknown_setting_error(name);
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
        return unknown_setting_error(name);
    }
    const auto result = cfg::store().set_text(setting->config_name, value);
    if (!result) {
        return invalid(result.error().message);
    }
    return CommandResult::success("OK\n");
}

CommandResult reset_setting(nexus::InterfaceId, std::string_view args)
{
    const std::string_view name = nexus::cli::trim(args);
    if (name.empty() || name.find_first_of(" \t") != std::string_view::npos) {
        return invalid("Usage: wifi reset <setting>");
    }
    const WifiSetting *setting = find_setting(name);
    if (!setting) {
        return unknown_setting_error(name);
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
                         std::vector<std::string> usage,
                         std::optional<nexus::CommandId> permission) {
        ok &= registry.add_cli(std::move(prefix), std::move(handler), std::move(usage),
                               permission) ==
              nexus::CliRegisterError::None;
    };

    /* The general prefix provides help; the more specific prefixes below win
     * for get/set/reset because Nexus always picks the longest match. */
    add("wifi ", [&registry](nexus::InterfaceId, std::string_view args) {
        args = nexus::cli::trim(args);
        if (!args.empty() && args != "help") {
            return invalid("Unknown Wi-Fi command; type wifi help");
        }
        return CommandResult::success(registry.cli_help("wifi"));
    }, {"wifi help"}, std::nullopt);
    using namespace nexus::permission;
    add("wifi status", status_command, {"wifi status [--json]"}, kCliRead);
    add("wifi get ", get_setting, {"wifi get <setting|all>"}, kCliRead);
    add("wifi set ", set_setting, {"wifi set <setting> <value>"}, kCliWrite);
    add("wifi reset ", reset_setting, {"wifi reset <setting>"}, kCliWrite);
    add("network status", network_status_command, {"network status [--json]"}, kCliRead);
    /* The settings get, set and reset accept. */
    std::string settings = "wifi settings:";
    for (const WifiSetting &setting : kWifiSettings) {
        settings += " " + std::string(setting.name);
    }
    settings += " all";
    registry.add_cli_usage({std::move(settings)});
    return ok;
}

}  // namespace net
