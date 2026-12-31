#include "auth_check.hpp"

namespace web {

std::optional<Credentials> parse_basic(std::string_view header)
{
    constexpr std::string_view kScheme = "Basic ";
    constexpr std::string_view kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!header.starts_with(kScheme)) {
        return std::nullopt;
    }
    header.remove_prefix(kScheme.size());

    std::string text;
    uint32_t bits = 0;
    int count = 0;
    for (const char c : header.substr(0, header.find('='))) {
        const size_t value = kAlphabet.find(c);
        if (value == std::string_view::npos) {
            return std::nullopt;
        }
        bits = (bits << 6) | value;
        count += 6;
        if (count >= 8) {
            count -= 8;
            text += static_cast<char>((bits >> count) & 0xff);
        }
    }
    const size_t colon = text.find(':');
    if (colon == std::string::npos) {
        return std::nullopt;
    }
    return Credentials{text.substr(0, colon), text.substr(colon + 1)};
}

}  // namespace web
