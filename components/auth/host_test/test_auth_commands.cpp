/* Drives the commands through the real dispatcher. */
#include <cstdio>

#include "auth_commands.hpp"
#include "fake_hasher.hpp"
#include "nexus.hpp"

using namespace auth;
using nexus::ErrorCode;
using namespace std::chrono_literals;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

struct NoLock final : nexus::ExecutionLock {
    bool try_lock_for(std::chrono::milliseconds) override { return true; }
    void unlock() override {}
};

int main()
{
    FakeHasher hasher;
    std::chrono::milliseconds now{0};
    MemoryStorage storage;
    Auth a(hasher, [&] { return now; }, storage);
    nexus::CommandRegistry registry;
    NoLock lock;
    CHECK(register_commands(registry, a));
    CHECK(!register_commands(registry, a));   /* numbers already taken */
    CHECK(a.set_password(kAdmin, "1234"));

    nexus::Nexus uart(4, registry, lock, a);
    nexus::Nexus radio(1, registry, lock, a);
    const auto code = [](nexus::Nexus &n, const char *command) {
        return static_cast<ErrorCode>(n.submit(command).errorCode);
    };
    const auto ok = [&](nexus::Nexus &n, const char *command) {
        return code(n, command) == ErrorCode::None;
    };

    CHECK(code(uart, "103 07") == ErrorCode::NotAuthorized);
    CHECK(code(uart, "101 01 9999") == ErrorCode::NotAuthorized);
    CHECK(code(uart, "101 77 1234") == ErrorCode::NotAuthorized);
    CHECK(code(uart, "101") == ErrorCode::NotAuthorized);
    CHECK(uart.submit("101 01 1234").message == "Logged in as 01");

    /* whoami: needs permission like any command, and names the sender. */
    CHECK(uart.submit("110").message == "01 ADMIN");
    CHECK(!ok(uart, "1101"));
    CHECK(code(radio, "110") == ErrorCode::NotAuthorized);
    CHECK(ok(uart, "106 00 110"));
    CHECK(radio.submit("110").message == "00 NOBODY");
    CHECK(ok(uart, "107 00 110") && ok(uart, "103 09"));
    CHECK(ok(uart, "105 09 9999") && ok(uart, "106 09 110") && ok(radio, "101099999"));
    CHECK(radio.submit("110").message == "09");         /* no name */
    CHECK(ok(radio, "102") && ok(uart, "104 09"));

    CHECK(ok(uart, "103 07 7980"));                 /* name "OP" */
    CHECK(!ok(uart, "103 07"));                     /* exists */
    CHECK(!ok(uart, "103 08 7"));
    CHECK(!ok(uart, "103 08 793280") && !a.user_exists(8));    /* "O P" */
    CHECK(!ok(uart, "103 08 7995") && !a.user_exists(8));      /* "O_" */
    CHECK(ok(uart, "103 08 9798") && a.user_name(8) == "AB"); /* lowercase codes */
    CHECK(ok(uart, "104 08"));                   /* odd length name */
    CHECK(ok(uart, "105 07 7777"));
    CHECK(!ok(uart, "105 07 12"));
    CHECK(ok(uart, "106 07 103"));
    CHECK(!ok(uart, "106 07103 1"));
    CHECK(ok(uart, "106 07 001") && ok(uart, "107 07 001"));

    CHECK(ok(radio, "101077777"));
    CHECK(ok(radio, "10309"));                      /* create user, as granted */
    CHECK(code(radio, "10409") == ErrorCode::NotAuthorized);
    CHECK(ok(uart, "107 07 103"));
    CHECK(code(radio, "10310") == ErrorCode::NotAuthorized);
    CHECK(ok(radio, "102") && a.current_user(1) == kNobody);

    /* Idle timeout: own interface, or the one named by the last digit. */
    CHECK(uart.submit("109").message == "3");
    CHECK(ok(uart, "108 006"));
    CHECK(ok(uart, "108 000 2"));
    CHECK(a.idle_timeout(4) == 60s && a.idle_timeout(2) == 0s);
    CHECK(uart.submit("109 2").message == "0");
    CHECK(!ok(uart, "108 6"));
    CHECK(!ok(uart, "108 0060"));               /* 0 is not an interface */

    /* get_target_interface agrees with the handlers. */
    const auto target = [&](nexus::CommandId id, const char *args) {
        return registry.find(id)->get_target_interface(args);
    };
    CHECK(!target(command::kSetIdleTimeout, "006"));
    CHECK(target(command::kSetIdleTimeout, "0062") == 2);
    CHECK(!target(command::kSetIdleTimeout, "62"));
    CHECK(!target(command::kGetIdleTimeout, ""));
    CHECK(target(command::kGetIdleTimeout, "5") == 5);

    /* Without 001 a user can use these on their own interface only. */
    CHECK(ok(uart, "106 07 108") && ok(uart, "106 07 109"));
    CHECK(ok(radio, "101077777"));
    CHECK(ok(radio, "109") && ok(radio, "1091") && ok(radio, "1080061"));
    CHECK(code(radio, "1092") == ErrorCode::NotAuthorized);
    CHECK(code(radio, "1080092") == ErrorCode::NotAuthorized);
    CHECK(a.idle_timeout(2) == 0s);             /* unchanged */
    CHECK(ok(uart, "106 07 001"));
    CHECK(ok(radio, "1092") && ok(radio, "1080092"));
    CHECK(a.idle_timeout(2) == 90s);
    CHECK(ok(radio, "102"));

    /* Login and logout work whatever the permission lists say. */
    CHECK(!ok(uart, "107 00 101"));
    CHECK(ok(uart, "104 07") && !ok(uart, "104 01"));
    CHECK(!a.user_exists(7));

    std::printf("%d failures\n", failures);
    return failures != 0;
}
