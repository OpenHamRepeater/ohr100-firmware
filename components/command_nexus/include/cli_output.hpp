#pragma once

#include <string>
#include <string_view>

namespace nexus::cli {

inline std::string_view trim(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

/* Informational commands accept no option or a single trailing --json. */
// TODO this really doesn't need to both return a bool and set the `json` bool ref. Just return a bool and the caller can store in a variable
inline bool parse_json_option(std::string_view arguments, bool &json)
{
    arguments = trim(arguments);
    if (arguments.empty()) {
        json = false;
        return true;
    }
    if (arguments == "--json") {
        json = true;
        return true;
    }
    return false;
}

/* Returns a properly JSON quoted */
inline std::string json_quote(std::string_view value)
{
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() + 2);
    result += '"';
    for (const unsigned char c : value) {
        switch (c) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\b': result += "\\b"; break;
        case '\f': result += "\\f"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (c < 0x20) {
                result += "\\u00";
                result += hex[c >> 4];
                result += hex[c & 0x0f];
            } else {
                result += static_cast<char>(c);
            }
        }
    }
    result += '"';
    return result;
}

}  // namespace nexus::cli
