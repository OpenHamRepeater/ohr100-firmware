#include <chrono>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>

#include "nexus.hpp"
#include "ipv4.hpp"
#include "timekeeping.hpp"

namespace timekeeping {
std::optional<std::time_t> test_last_sync;

std::optional<std::time_t> last_sync()
{
    return test_last_sync;
}
}  // namespace timekeeping

namespace {
struct TestLock final : nexus::ExecutionLock {
    std::timed_mutex mutex;
    bool try_lock_for(std::chrono::milliseconds timeout) override
    {
        return mutex.try_lock_for(timeout);
    }
    void unlock() override { mutex.unlock(); }
};

struct AllowAll final : nexus::Authorizer {
    bool may_run(nexus::InterfaceId, nexus::CommandId) override { return true; }
};
}  // namespace

int main()
{
    if (!cfg::is_hostname("pool.ntp.org") || !cfg::is_hostname("ntp1") ||
        cfg::is_hostname("192.0.2.10") || cfg::is_hostname("300.1.1.1") ||
        cfg::is_hostname("-bad.example") || cfg::is_hostname("bad_name") ||
        cfg::is_hostname("a..b") || cfg::is_hostname("")) return 5;

    nexus::CommandRegistry registry;
    if (!timekeeping::register_cli_commands(registry)) return 1;
    TestLock lock;
    AllowAll authorizer;
    nexus::Nexus nexus(4, registry, lock, authorizer);

    auto result = nexus.submit_cli("time status");
    if (!result.ok() || result.message.find("Current time: ") != 0 ||
        result.message.find("Last NTP sync: never") == std::string::npos) return 2;
    timekeeping::test_last_sync = 86'400;
    result = nexus.submit_cli("time status --json");
    if (!result.ok() || result.message.find(
        "\"last_ntp_sync\":\"1970-01-02 00:00:00 UTC\"") == std::string::npos) return 3;
    result = nexus.submit_cli("time status --bad");
    if (result.errorCode != static_cast<uint8_t>(nexus::ErrorCode::InvalidArgument)) return 4;

    std::puts("Time CLI test passed");
}
