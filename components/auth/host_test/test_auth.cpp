#include <cstdio>

#include "fake_hasher.hpp"

using namespace auth;
using namespace std::chrono_literals;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

int main()
{
    FakeHasher hasher;
    std::chrono::milliseconds now{0};
    MemoryStorage storage;
    Auth a(hasher, [&] { return now; }, storage);

    /* Out of the box only admin can log in, with the factory password. */
    CHECK(!a.may_run(4, 100) && !a.may_run(4, 1));
    CHECK(a.may_run(4, command::kLogin) && a.may_run(4, command::kLogout));
    CHECK(!a.login(4, kAdmin, "") && !a.login(4, kNobody, ""));
    CHECK(a.login(4, kAdmin, "123456"));
    a.end_session(4);
    CHECK(!a.set_password(kNobody, "1234"));
    for (const char *bad : {"", "123", "12345678901234567", "12a4", "12 4"}) {
        CHECK(!a.set_password(kAdmin, bad));
    }

    CHECK(a.set_password(kAdmin, "1234"));
    CHECK(!a.login(4, kAdmin, "1235") && !a.login(0, kAdmin, "1234"));
    CHECK(a.login(4, kAdmin, "1234"));
    CHECK(a.current_user(4) == kAdmin && a.current_user(5) == kNobody);
    CHECK(a.may_run(4, 999) && a.may_run(4, nexus::kOtherInterfaceCommandId));
    CHECK(!a.may_run(5, 999));
    CHECK(!a.login(4, kAdmin, "0000") && a.current_user(4) == kAdmin);

    /* Idle timeout: allowed commands restart it, refused ones do not. */
    now += 29s;
    CHECK(a.may_run(4, 100));
    now += 29s;
    CHECK(a.current_user(4) == kAdmin);
    now += 1s;
    CHECK(a.current_user(4) == kNobody && !a.may_run(4, 100));

    CHECK(a.create_user(7, "op") && !a.create_user(7) && !a.create_user(100));
    CHECK(!a.remove_user(kAdmin) && !a.remove_user(kNobody) && !a.remove_user(8));
    CHECK(a.set_password(7, "7777") && a.grant_command(7, 200));
    CHECK(!a.grant_command(8, 100) && !a.grant_command(7, 1000));
    a.grant_command(kNobody, 100);

    CHECK(a.login(1, 7, "7777"));
    CHECK(a.may_run(1, 200) && a.may_run(1, 100) && !a.may_run(1, 201));
    CHECK(!a.may_run(1, nexus::kOtherInterfaceCommandId));
    CHECK(a.grant_command(7, nexus::kOtherInterfaceCommandId));
    CHECK(a.may_run(1, nexus::kOtherInterfaceCommandId) && !a.may_run(1, 201));
    CHECK(a.revoke_command(7, 200) && !a.may_run(1, 200));
    CHECK(!a.revoke_command(7, 200));

    a.end_session(1);
    CHECK(a.current_user(1) == kNobody);

    a.set_idle_timeout(1, 0s);
    CHECK(a.login(1, 7, "7777"));
    now += 1000h;
    CHECK(a.current_user(1) == 7);
    CHECK(a.remove_user(7) && a.current_user(1) == kNobody);
    CHECK(a.create_user(7) && !a.login(1, 7, "7777"));    /* nothing carried over */

    /* Everything saved comes back; sessions do not. */
    CHECK(a.create_user(9, "saved") && a.set_password(9, "9999"));
    CHECK(a.grant_command(9, 300) && a.set_idle_timeout(2, 90s));
    CHECK(a.set_password(kAdmin, "5555"));
    CHECK(a.login(3, 9, "9999"));
    Auth b(hasher, [&] { return now; }, storage);
    CHECK(b.current_user(3) == kNobody && b.idle_timeout(2) == 90s);
    CHECK(!b.login(3, kAdmin, "123456") && b.login(3, kAdmin, "5555"));
    CHECK(b.login(3, 9, "9999") && b.may_run(3, 300) && !b.may_run(3, 301));

    /* A change that cannot be saved does not happen. */
    storage.fail = true;
    CHECK(!b.create_user(10) && !b.user_exists(10));
    CHECK(!b.remove_user(9) && b.current_user(3) == 9);
    CHECK(!b.set_password(9, "1111") && b.login(3, 9, "9999"));
    CHECK(!b.grant_command(9, 301) && !b.revoke_command(9, 300) && b.may_run(3, 300));
    CHECK(!b.set_idle_timeout(2, 10s) && b.idle_timeout(2) == 90s);
    CHECK(!b.factory_reset() && b.current_user(3) == 9);
    storage.fail = false;

    CHECK(!b.set_idle_timeout(0, 10s) && !b.set_idle_timeout(1, kMaxIdleTimeout + 1s));

    /* Too much to save is refused, and what was there stays. */
    bool full = false;
    for (nexus::CommandId id = 100; id <= 999 && !full; id++) {
        full = !b.grant_command(9, id) || !b.grant_command(kNobody, id) ||
               !b.grant_command(kAdmin, id);
    }
    CHECK(full && storage.saved.size() <= kMaxSavedBytes);

    CHECK(b.factory_reset() && !b.user_exists(9) && b.current_user(3) == kNobody);
    CHECK(b.idle_timeout(2) == 90s && b.login(3, kAdmin, "123456"));   /* a setting */

    /* Changed behind Auth's back, as from the web: applies at once. */
    storage.timeouts[3] = 5s;
    now += 5s;
    CHECK(b.current_user(3) == kNobody);
    CHECK(b.login(3, kAdmin, "123456"));
    /* Timeouts are not part of the saved users. */
    const auto users_only = storage.saved;
    CHECK(b.set_idle_timeout(4, 60s) && storage.saved == users_only);

    /* Damaged data of any length gives the factory defaults. */
    CHECK(b.create_user(9));
    const auto good = storage.saved;
    for (size_t size = 1; size < good.size(); size++) {
        storage.saved.assign(good.begin(), good.begin() + size);
        Auth c(hasher, [&] { return now; }, storage);
        CHECK(!c.user_exists(9) && c.login(1, kAdmin, "123456"));
    }
    storage.saved = good;
    storage.saved[0] = 99;          /* unknown version */
    Auth d(hasher, [&] { return now; }, storage);
    CHECK(!d.user_exists(9));

    std::printf("%d failures\n", failures);
    return failures != 0;
}
