#pragma once

#include <expected>
#include <string>
#include <string_view>

namespace cfg {
struct Error {
    int code;
    std::string message;
};
template <typename T = void>
using Result = std::expected<T, Error>;
class Store {
public:
    Result<std::string> get_text(std::string_view name) const;
    Result<> set_text(std::string_view name, std::string_view value);
    Result<> reset(std::string_view name);
};
Store &store();
}  // namespace cfg
