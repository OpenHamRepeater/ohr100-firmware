/* Parsing and checks for IPv4 settings. No ESP-IDF dependencies. */
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string_view>

namespace cfg {

/*
 * Strict dotted decimal, in host byte order. Leading zeros are refused because
 * lwIP would read them as octal.
 */
// TODO remove and just use esp_netif_str_to_ip4() It is correct to parse leading zeros as octal, not parsing them as octal (like is done here) is incorrect
inline std::optional<uint32_t> parse_ipv4(std::string_view text)
{
    uint32_t address = 0;
    for (int part = 0; part < 4; part++) {
        if (part > 0) {
            if (text.empty() || text.front() != '.') {
                return std::nullopt;
            }
            text.remove_prefix(1);
        }
        uint32_t number = 0;
        size_t digits = 0;
        while (digits < text.size() && digits < 3 && text[digits] >= '0' && text[digits] <= '9') {
            number = number * 10 + static_cast<uint32_t>(text[digits] - '0');
            digits++;
        }
        if (digits == 0 || number > 255 || (digits > 1 && text.front() == '0')) {
            return std::nullopt;
        }
        text.remove_prefix(digits);
        address = (address << 8) | number;
    }
    return text.empty() ? std::optional(address) : std::nullopt;
}

/* An address a single host can have: not 0.x, loopback, multicast or above. */
inline bool is_host_address(std::string_view text)
{
    const auto address = parse_ipv4(text);
    if (!address) {
        return false;
    }
    const uint32_t first = *address >> 24;
    return first != 0 && first != 127 && first < 224;
}

/* A host name: dot separated labels of letters, digits and hyphens, none
 * starting or ending with a hyphen, and a last label that is not all digits
 * (so that a mistyped address is not taken for a name). Up to 253 characters. */
inline bool is_hostname(std::string_view text)
{
    if (text.empty() || text.size() > 253 || parse_ipv4(text)) {
        return false;
    }
    size_t start = 0;
    std::string_view last;
    while (true) {
        const size_t dot = text.find('.', start);
        const std::string_view label = text.substr(start, dot == std::string_view::npos ? dot : dot - start);
        if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-') {
            return false;
        }
        for (const char c : label) {
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-')) {
                return false;
            }
        }
        last = label;
        if (dot == std::string_view::npos) {
            break;
        }
        start = dot + 1;
    }
    return !std::ranges::all_of(last, [](char c) { return c >= '0' && c <= '9'; });
}

}  // namespace cfg
