#include "auth_check.hpp"

#include <algorithm>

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

    // Decode base64 creds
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

    // split decoded creds into username and password
    const size_t colon = text.find(':');
    if (colon == std::string::npos) {
        return std::nullopt;
    }
    return Credentials{text.substr(0, colon), text.substr(colon + 1)};
}

std::chrono::seconds LoginLimiter::wait(uint32_t client, std::chrono::milliseconds now) const
{
    for (const Entry &entry : entries_) {
        if (entry.failures >= kFreeTries && entry.client == client && now - entry.last < kWait) {
            return std::chrono::ceil<std::chrono::seconds>(kWait - (now - entry.last));
        }
    }
    return {};
}

void LoginLimiter::failed(uint32_t client, std::chrono::milliseconds now)
{
    auto entry = std::ranges::find_if(entries_, [client](const Entry &e) {
        return e.failures > 0 && e.client == client;
    });
    if (entry == entries_.end()) {
        entry = std::ranges::min_element(entries_, {}, [](const Entry &e) {
            return e.failures > 0 ? e.last.count() : -1;
        });
        *entry = {client, 0, {}};
    }
    entry->failures = std::min(entry->failures + 1, kFreeTries);
    entry->last = now;
}

void LoginLimiter::succeeded(uint32_t client)
{
    for (Entry &entry : entries_) {
        if (entry.client == client) {
            entry = {};
        }
    }
}

}  // namespace web
