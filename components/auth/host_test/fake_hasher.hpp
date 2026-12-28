/* Stand-ins for tests only. */
#pragma once

#include "auth.hpp"

struct FakeHasher final : auth::PasswordHasher {
    std::string hash(std::string_view p) override { return "#" + std::string(p); }
    bool matches(std::string_view p, std::string_view h) override { return hash(p) == h; }
};

struct MemoryStorage final : auth::AuthStorage {
    std::vector<uint8_t> saved;
    std::map<nexus::InterfaceId, std::chrono::seconds> timeouts;
    bool fail = false;
    std::vector<uint8_t> load() override { return saved; }
    bool save(const std::vector<uint8_t> &data) override
    {
        if (!fail) {
            saved = data;
        }
        return !fail;
    }
    std::chrono::seconds load_timeout(nexus::InterfaceId i) override
    {
        return timeouts.contains(i) ? timeouts[i] : auth::kDefaultIdleTimeout;
    }
    bool save_timeout(nexus::InterfaceId i, std::chrono::seconds t) override
    {
        if (!fail) {
            timeouts[i] = t;
        }
        return !fail;
    }
};
