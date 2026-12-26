/* What the network settings are. Storage is handled by config_store. */
#include "settings.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

#include "config_store.hpp"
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

constexpr cfg::Item kItems[] = {
    {.key = "ssid", .type = cfg::Type::Str, .dtmf_id = 100,
     .min = 0, .max = kSsidMaxLength, .check = check_ssid},
    {.key = "password", .type = cfg::Type::Str, .dtmf_id = 101, .flags = cfg::fSecret,
     .min = 0, .max = kHexKeyLength, .check = check_password},
    {.key = "channel", .type = cfg::Type::Int, .dtmf_id = 102,
     .def_int = 6, .min = 1, .max = 11},
    {.key = "ap_password", .type = cfg::Type::Str, .dtmf_id = 103, .flags = cfg::fSecret,
     .def_str = "openhamrepeater", .min = kPasswordMinLength, .max = kPasswordMaxLength,
     .check = check_ap_password},
    {.key = "ap_mode", .type = cfg::Type::Int, .dtmf_id = 104,
     .def_int = static_cast<int32_t>(ApMode::Fallback), .min = 0, .max = 3},
};

}  // namespace

esp_err_t add_settings(std::function<void()> on_change)
{
    return cfg::store().add_module({.name = "wifi", .items = kItems, .on_change = std::move(on_change)});
}

}  // namespace net
