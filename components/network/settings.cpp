/* What the network settings are. Storage is handled by config_store. */
#include "settings.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

#include "config_store.hpp"
#include "ipv4.hpp"
#include "network.hpp"

namespace net {
namespace {

bool printable_ascii(std::string_view s)
{
    return std::ranges::all_of(s, [](unsigned char c) { return c >= 0x20 && c <= 0x7e; });
}

const char *check_ssid(std::string_view s)
{
    const auto control = [](unsigned char c) { return c < 0x20 || c == 0x7f; };
    return std::ranges::any_of(s, control) ? "cannot contain control characters" : nullptr;
}

/* For joining a network: empty (open), a passphrase, or a 64 digit hex key. */
const char *check_password(std::string_view s)
{
    if (s.size() == kHexKeyLength) {
        const auto hex = [](unsigned char c) { return std::isxdigit(c) != 0; };
        return std::ranges::all_of(s, hex) ? nullptr : "must be hexadecimal at 64 characters";
    }
    if (!s.empty() && s.size() < kPasswordMinLength) {
        return "must be empty or at least 8 characters";
    }
    return printable_ascii(s) ? nullptr : "must use plain ASCII characters";
}

const char *check_ap_password(std::string_view s)
{
    return printable_ascii(s) ? nullptr : "must use plain ASCII characters";
}

const char *check_address(std::string_view s)
{
    return cfg::is_host_address(s) ? nullptr : "is not a usable host address";
}

constexpr cfg::Item kItems[] = {
    {.key = "ssid", .type = cfg::Type::Str,
     .min = 0, .max = kSsidMaxLength, .check = check_ssid},
    {.key = "password", .type = cfg::Type::Str,
     .min = 0, .max = kHexKeyLength, .check = check_password},
    {.key = "ap_password", .type = cfg::Type::Str,
     .def_str = "openhamrepeater", .min = kPasswordMinLength, .max = kPasswordMaxLength,
     .check = check_ap_password},
    {.key = "ap_mode", .type = cfg::Type::Int,
     .def_int = static_cast<int32_t>(ApMode::Fallback), .min = 0, .max = 3},
    {.key = "ip", .type = cfg::Type::Ip4, .check = check_address},
    {.key = "netmask", .type = cfg::Type::Int,      /* prefix length; 0 if not set */
     .min = 0, .max = 32},
    {.key = "gateway", .type = cfg::Type::Ip4, .check = check_address},
    {.key = "dns", .type = cfg::Type::Ip4, .check = check_address},
};

}  // namespace

esp_err_t add_settings(std::function<void()> on_change)
{
    return cfg::store().add_module({.name = "wifi", .items = kItems, .on_change = std::move(on_change)});
}

}  // namespace net
