/* What the Wi-Fi settings are. Storage is handled by config_store. */
#include "wifi_settings.hpp"

#include <algorithm>
#include <utility>

#include "config_store.hpp"

namespace wifi {
namespace {

const char *check_ssid(std::string_view s)
{
    const auto control = [](unsigned char c) { return c < 0x20 || c == 0x7f; };
    return std::ranges::any_of(s, control) ? "cannot contain control characters" : nullptr;
}

const char *check_password(std::string_view s)
{
    const auto unusable = [](unsigned char c) { return c < 0x20 || c > 0x7e; };
    return std::ranges::any_of(s, unusable) ? "must use plain ASCII characters" : nullptr;
}

constexpr cfg::Item kItems[] = {
    {.key = "ssid", .type = cfg::Type::Str, .dtmf_id = 100,
     .def_str = "OHR100", .min = 1, .max = kSsidMaxLength, .check = check_ssid},
    {.key = "password", .type = cfg::Type::Str, .dtmf_id = 101, .flags = cfg::fSecret,
     .def_str = "changeme123", .min = kPasswordMinLength, .max = kPasswordMaxLength,
     .check = check_password},
    {.key = "channel", .type = cfg::Type::Int, .dtmf_id = 102,
     .def_int = 6, .min = 1, .max = 11},
};

}  // namespace

esp_err_t register_settings(std::function<void()> on_change)
{
    return cfg::store().add_module({.name = "wifi", .items = kItems, .on_change = std::move(on_change)});
}

}  // namespace wifi
