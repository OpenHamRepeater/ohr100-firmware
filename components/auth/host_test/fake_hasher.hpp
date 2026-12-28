/* Stand-ins for tests only. */
#pragma once

#include "auth.hpp"

struct FakeHasher final : auth::PasswordHasher {
    std::string hash(std::string_view p) override { return "#" + std::string(p); }
    bool matches(std::string_view p, std::string_view h) override { return hash(p) == h; }
};

struct MemoryStorage final : auth::UserStorage {
    std::vector<uint8_t> saved;
    bool fail = false;
    std::vector<uint8_t> load() override { return saved; }
    bool save(const std::vector<uint8_t> &data) override
    {
        if (!fail) {
            saved = data;
        }
        return !fail;
    }
};
