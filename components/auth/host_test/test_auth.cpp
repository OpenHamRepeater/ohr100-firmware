#include <algorithm>
#include <cstdio>

#include "fake_hasher.hpp"

using namespace auth;
using namespace std::chrono_literals;

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static void test_login_by_name()
{
    FakeHasher hasher;
    struct Memory final : AuthStorage {
        std::vector<uint8_t> data;
        std::vector<uint8_t> load() override { return data; }
        bool save(const std::vector<uint8_t> &next) override { data = next; return true; }
        std::chrono::seconds load_timeout(nexus::InterfaceId) override { return {}; }
        bool save_timeout(nexus::InterfaceId, std::chrono::seconds) override { return true; }
    } storage;
    Auth auth(hasher, [] { return std::chrono::milliseconds(0); }, storage);
    CHECK(auth.verify("admin", "123456") == kAdmin);
    CHECK(!auth.verify("admin", "999999"));
    CHECK(!auth.verify("", "123456") && !auth.verify("nobody", ""));
    CHECK(!auth.create_user(2, "Admin"));
    CHECK(auth.create_user(2) && auth.create_user(3));    /* unnamed may repeat */
    CHECK(auth.create_user(4, "op") && auth.set_password(4, "4444"));
    CHECK(auth.verify("Op", "4444") == 4);
    CHECK(!auth.has_permission(4, nexus::permission::kRestRead));
    CHECK(auth.grant_command(4, nexus::permission::kRestRead));
    CHECK(auth.has_permission(4, nexus::permission::kRestRead));
    CHECK(!auth.has_permission(4, nexus::permission::kRestWrite));
    CHECK(auth.has_permission(kAdmin, nexus::permission::kRestWrite));
    CHECK(!Auth::import_users({{0, "nobody"}, {1, "admin", "123456"}, {2, "ADMIN"}}, hasher));
}

int main()
{
    test_login_by_name();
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

    /* keep_alive() restarts the timer, but never brings a session back. */
    CHECK(a.login(4, kAdmin, "1234"));
    for (int i = 0; i < 5; i++) {
        now += 29s;
        a.keep_alive(4);
    }
    CHECK(a.current_user(4) == kAdmin);
    now += 30s;
    a.keep_alive(4);
    CHECK(a.current_user(4) == kNobody);
    /* The timeout is reported once, whether or not anything else saw it first. */
    CHECK(a.take_timeout(4) && !a.take_timeout(4));
    CHECK(a.login(4, kAdmin, "1234"));
    now += 29s;
    CHECK(!a.take_timeout(4) && a.current_user(4) == kAdmin);
    now += 1s;
    CHECK(a.take_timeout(4) && a.current_user(4) == kNobody);
    CHECK(a.login(4, kAdmin, "1234"));
    a.end_session(4);                   /* logging out is not a timeout */
    now += 30s;
    CHECK(!a.take_timeout(4));
    a.keep_alive(5);                    /* nobody logged in: nothing happens */
    CHECK(a.current_user(5) == kNobody);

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

    /* Export redacts; no saved data means the factory users. */
    const auto factory = Auth::export_users({});
    CHECK(factory.size() == 2 && factory[0].id == 0 && factory[0].password.empty());
    CHECK(factory[1].name == "ADMIN" && factory[1].password == "000000" &&
          factory[1].commands == std::vector<int>{0});
    CHECK(!Auth::import_users(factory, hasher));    /* redacted */

    CHECK(!b.set_password(kAdmin, "0000") && !b.set_password(kAdmin, "000000"));

    const UserRecord nobody{.id = 0, .name = "nobody"};
    const UserRecord admin{.id = 1, .name = "admin", .password = "2468", .commands = {0}};
    const UserRecord op{.id = 7, .name = "op", .password = "1357", .commands = {300, 1}};
    const auto built = Auth::import_users({nobody, admin, op}, hasher);
    CHECK(built.has_value());
    const auto again = Auth::export_users(*built);
    CHECK(again.size() == 3 && again[2].name == "OP" && again[2].password == "000000" &&
          again[2].commands == (std::vector<int>{1, 300}));

    const auto refused = [&](std::vector<UserRecord> records) {
        const auto result = Auth::import_users(records, hasher);
        return !result && !result.error().empty();
    };
    CHECK(refused({}) && refused({nobody}) && refused({admin}));
    CHECK(refused({nobody, {.id = 1, .name = "admin"}}));       /* no password */
    CHECK(refused({nobody, admin, admin}));
    for (const UserRecord &bad :
         {UserRecord{.id = 100}, UserRecord{.id = -1}, UserRecord{.id = 263},
          UserRecord{.id = 2, .name = std::string(33, 'a')},
          UserRecord{.id = 2, .password = "0000"}, UserRecord{.id = 2, .password = "12"},
          UserRecord{.id = 2, .commands = {1000}},
          UserRecord{.id = 2, .commands = {-1}}}) {
        CHECK(refused({nobody, admin, bad}));
    }
    CHECK(refused({{.id = 0, .password = "1234"}, admin}));

    /* Data replaced from outside takes effect at once and ends sessions. */
    CHECK(b.login(3, kAdmin, "123456"));
    storage.saved = *built;
    CHECK(b.current_user(3) == kNobody);
    CHECK(!b.login(3, kAdmin, "123456") && b.login(3, 7, "1357") && b.may_run(3, 300));
    CHECK(b.grant_command(7, 301));         /* our own change keeps the session */
    CHECK(b.current_user(3) == 7 && b.may_run(3, 301));

    /* Names: letters and digits, stored uppercase, however they arrive. */
    CHECK(standard_name("Op7z") == "OP7Z" && standard_name("") == "");
    CHECK(standard_name(std::string(kMaxNameLength, 'a')).has_value());
    CHECK(!standard_name(std::string(kMaxNameLength + 1, 'a')));
    for (const char *bad : {"a b", "a_b", "a-b", "a;", "\xc3\xa9", "@", "[", "`", "{", "/", ":"}) {
        CHECK(!standard_name(bad));
        CHECK(!b.create_user(60, bad) && !b.user_exists(60));
        CHECK(refused({nobody, admin, {.id = 2, .name = bad}}));
    }
    CHECK(b.create_user(60, "kc1abc") && b.user_name(60) == "KC1ABC");

    /* Saved by earlier firmware: "ab_cd", which becomes "ABCD". */
    CHECK(b.factory_reset() && b.create_user(61, "ABXCD"));
    auto older = storage.saved;
    const std::string_view saved_name = "ABXCD", old_name = "ab_cd";
    const auto at = std::search(older.begin(), older.end(), saved_name.begin(), saved_name.end());
    CHECK(at != older.end());
    if (at != older.end()) {
        std::copy(old_name.begin(), old_name.end(), at);
    }
    storage.saved = older;
    CHECK(b.user_name(61) == "ABCD");

    std::printf("%d failures\n", failures);
    return failures != 0;
}
