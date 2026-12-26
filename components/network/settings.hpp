#pragma once

#include <functional>

#include "esp_err.h"

namespace net {

esp_err_t add_settings(std::function<void()> on_change);

}  // namespace net
