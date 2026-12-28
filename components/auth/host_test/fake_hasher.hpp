/* Not a real hash: tests only. */
#pragma once

#include "auth.hpp"

struct FakeHasher final : auth::PasswordHasher {
    std::string hash(std::string_view p) override { return "#" + std::string(p); }
    bool matches(std::string_view p, std::string_view h) override { return hash(p) == h; }
};
