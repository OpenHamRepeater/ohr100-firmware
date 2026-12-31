/* HTTP basic auth parsing. Plain C++, tested on a PC. */
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace web {

struct Credentials {
    std::string name, password;
};

/* From an Authorization header's value. */
std::optional<Credentials> parse_basic(std::string_view header);

}  // namespace web
