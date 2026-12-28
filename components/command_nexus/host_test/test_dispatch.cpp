/* Runs on a PC. See tests/unit/test_nexus_host.py. */
#include <atomic>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

#include "nexus.hpp"

using namespace nexus;
using namespace std::chrono_literals;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static bool is(const CommandResult &result, ErrorCode code)
{
    return result.errorCode == static_cast<uint8_t>(code);
}

struct TestLock final : ExecutionLock {
    std::timed_mutex mutex;
    std::atomic<bool> held{false};

    bool try_lock_for(std::chrono::milliseconds timeout) override
    {
        if (!mutex.try_lock_for(timeout)) {
            return false;
        }
        held = true;
        return true;
    }
    void unlock() override
    {
        held = false;
        mutex.unlock();
    }
};

struct TestAuth final : Authorizer {
    TestLock &lock;
    bool allow = true;
    bool allow_other = false;   /* command 001 */
    int calls = 0;
    InterfaceId source = 0;
    CommandId command = 0;

    explicit TestAuth(TestLock &l) : lock(l) {}
    bool may_run(InterfaceId s, CommandId c) override
    {
        CHECK(lock.held);   /* checked and run under one hold */
        calls++;
        source = s;
        if (c == kOtherInterfaceCommandId) {
            return allow_other;
        }
        command = c;
        return allow;
    }
};

/* A probe taking 2 digits and an optional target. */
static std::optional<InterfaceId> probe_target(std::string_view args)
{
    const auto parsed = parse_trailing_target(args, 2);
    return parsed ? parsed->target : std::nullopt;
}

static void test_dispatch()
{
    CommandRegistry registry;
    TestLock lock;
    TestAuth auth(lock);
    int runs = 0;
    registry.add({.id = 123,
                  .name = "probe",
                  .handler = [&](InterfaceId source, std::string_view args) {
                      CHECK(lock.held);
                      const auto parsed = parse_trailing_target(args, 2);
                      if (!parsed) {
                          return parsed.error();
                      }
                      runs++;
                      return CommandResult::success(
                          std::to_string(source) + ">" +
                          std::to_string(parsed->target.value_or(source)));
                  },
                  .get_target_interface = probe_target});
    registry.add({124, "no target", [&](InterfaceId, std::string_view args) {
                      return CommandResult::success(std::string(args));
                  }});
    Nexus uart(kUartInterface, registry, lock, auth, 0ms);
    Nexus radio(2, registry, lock, auth, 0ms);

    /* No target, or the sender itself: 001 is not needed. */
    CHECK(radio.submit("12345").message == "2>2");
    CHECK(radio.submit("123452").message == "2>2");
    CHECK(uart.submit("123 45 4\r\n").message == "4>4");
    CHECK(auth.source == kUartInterface && auth.command == 123);
    CHECK(radio.submit("124 12345").ok());   /* not a target: no function */

    /* Another interface needs 001. */
    const int before = runs;
    CHECK(is(radio.submit("123453"), ErrorCode::NotAuthorized));
    CHECK(is(uart.submit("123451"), ErrorCode::NotAuthorized));
    CHECK(runs == before && !lock.held);
    auth.allow_other = true;
    CHECK(radio.submit("123453").message == "2>3");
    CHECK(uart.submit("123451").message == "4>1");

    /* 001 does not stand in for the command's own permission. */
    auth.allow = false;
    CHECK(is(radio.submit("123453"), ErrorCode::NotAuthorized));
    CHECK(is(radio.submit("1234"), ErrorCode::NotAuthorized));
    auth.allow = true;

    CHECK(is(radio.submit("125"), ErrorCode::UnknownCommand));
    CHECK(is(radio.submit("1234"), ErrorCode::InvalidArgument));   /* from handler */
    CHECK(!lock.held);

    /* Another interface holds the lock. */
    lock.try_lock_for(0ms);
    const int calls = auth.calls;
    std::thread([&] {
        CHECK(is(radio.submit("12345"), ErrorCode::Busy));
        CHECK(is(radio.submit("x"), ErrorCode::InvalidArgument));  /* no waiting */
    }).join();
    CHECK(auth.calls == calls && lock.held);
    lock.unlock();
    CHECK(radio.submit("12345").ok());

    DenyAll deny;
    Nexus closed(1, registry, lock, deny, 0ms);
    CHECK(is(closed.submit("12345"), ErrorCode::NotAuthorized));
}

static void test_commands_never_overlap()
{
    CommandRegistry registry;
    TestLock lock;
    TestAuth auth(lock);
    std::atomic<int> inside{0};
    std::atomic<int> overlaps{0};
    std::atomic<int> runs{0};
    registry.add({.id = 100,
                  .name = "slow",
                  .handler = [&](InterfaceId, std::string_view) {
                      if (inside++ != 0) {
                          overlaps++;
                      }
                      std::this_thread::sleep_for(1ms);
                      inside--;
                      runs++;
                      return CommandResult::success();
                  }});

    std::vector<std::thread> threads;
    for (InterfaceId id = 1; id <= 4; id++) {
        threads.emplace_back([&, id] {
            Nexus nexus(id, registry, lock, auth, 10s);
            for (int i = 0; i < 25; i++) {
                if (!nexus.submit("100").ok()) {
                    overlaps++;
                }
            }
        });
    }
    for (auto &thread : threads) {
        thread.join();
    }
    CHECK(overlaps == 0 && runs == 100);
}

int main()
{
    test_dispatch();
    test_commands_never_overlap();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
