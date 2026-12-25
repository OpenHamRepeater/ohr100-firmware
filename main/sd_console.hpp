#pragma once

#include <string_view>

namespace sd_console {

/* Run the part of a serial command after "sd ". */
void run(std::string_view args);

}  // namespace sd_console
