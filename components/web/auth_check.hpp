/* HTTP basic auth parsing and the login rate limit. Plain C++, tested on a PC. */
#pragma once

#include <array>
#include <chrono>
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

/* After kFreeTries wrong passwords in a row, a client gets one try each
 * kWait. Clients are told apart by address, so one cannot lock out another.
 * Not thread safe. */
class LoginLimiter {
public:
    static constexpr int kFreeTries = 5;
    static constexpr std::chrono::seconds kWait{30};

    /* How long until this client may try again. Zero means now. */
    std::chrono::seconds wait(uint32_t client, std::chrono::milliseconds now) const;
    void failed(uint32_t client, std::chrono::milliseconds now);
    void succeeded(uint32_t client);

private:
    struct Entry {
        uint32_t client = 0;
        int failures = 0;       /* 0: unused */
        std::chrono::milliseconds last{};
    };
    /* When full, the client that failed longest ago is forgotten. */
    std::array<Entry, 16> entries_{};
};

}  // namespace web
