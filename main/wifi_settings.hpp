#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

#include "config_store.hpp"
#include "esp_err.h"

namespace wifi {

/* Config IDs for the Wi-Fi module: block 100-199. */
inline constexpr cfg::CfgId kSsid = 100;
inline constexpr cfg::CfgId kPassword = 101;
inline constexpr cfg::CfgId kChannel = 102;

inline constexpr size_t kSsidMaxLength = 32;
inline constexpr size_t kPasswordMinLength = 8;
inline constexpr size_t kPasswordMaxLength = 63;

/* on_change is called when any Wi-Fi setting changes. */
esp_err_t register_settings(std::function<void()> on_change);

}  // namespace wifi
