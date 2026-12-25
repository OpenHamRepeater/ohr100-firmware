#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

#include "config_store.hpp"
#include "esp_err.h"

namespace wifi {

/* Full config names for the Wi-Fi module. */
inline constexpr const char *kSsid = "wifi.ssid";
inline constexpr const char *kPassword = "wifi.password";
inline constexpr const char *kChannel = "wifi.channel";

inline constexpr size_t kSsidMaxLength = 32;
inline constexpr size_t kPasswordMinLength = 8;
inline constexpr size_t kPasswordMaxLength = 63;

/* on_change is called when any Wi-Fi setting changes. */
esp_err_t register_settings(std::function<void()> on_change);

}  // namespace wifi
