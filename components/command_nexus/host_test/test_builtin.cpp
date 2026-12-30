/* Runs on a PC. See tests/unit/test_nexus_host.py. */
#include <cstdio>

#include "builtin_commands.hpp"
#include "nexus.hpp"

using namespace nexus;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

struct NoLock final : ExecutionLock {
    bool try_lock_for(std::chrono::milliseconds) override { return true; }
    void unlock() override {}
};

struct Permissions final : Authorizer {
    bool allow = true;
    bool may_run(InterfaceId, CommandId) override { return allow; }
};

int main()
{
    CommandRegistry registry;
    NoLock lock;
    Permissions auth;
    InterfaceId entered = 0;
    CHECK(register_builtin_commands(registry, [&](InterfaceId id) {
        if (id != kUartInterface) {
            return false;
        }
        entered = id;
        return true;
    }));

    Nexus uart(kUartInterface, registry, lock, auth);
    Nexus radio(1, registry, lock, auth);

    CHECK(uart.submit("100").message == "Controller Active");
    CHECK(!uart.submit("1001").ok());

    auth.allow = false;
    CHECK(!uart.submit("100").ok() && !uart.submit("111").ok() && entered == 0);
    auth.allow = true;

    CHECK(!radio.submit("111").ok() && entered == 0);
    CHECK(!uart.submit("1111").ok() && entered == 0);
    CHECK(uart.submit("1 1 1\r\n").ok() && entered == kUartInterface);

    const auto cli = [&](std::string_view line) {
        return uart.submit_cli(line, [] { return CommandResult::success("fallback"); });
    };
    registry.add_cli("wifi get ", [](InterfaceId, std::string_view) {
        return CommandResult::success();
    }, {"wifi get <setting>"});
    registry.add_cli_usage({"exit", "wifix"});
    CHECK(cli("help").message == "exit\nhelp [command]\nwifi get <setting>\nwifix\n");
    CHECK(cli("help wifi").message == "wifi get <setting>\n");
    CHECK(!cli("help nope").ok());
    CHECK(!cli("helpme").ok());

    std::printf("%d failures\n", failures);
    return failures != 0;
}
