/*
 * Users, permissions and login sessions.
 *
 * Not thread safe: call it with the nexus ExecutionLock held, including
 * end_session() when a transport disconnects.
 */
#pragma once

#include <chrono>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "authorizer.hpp"

namespace auth {

/* Auth needs these two numbers: everyone may always run them. */
namespace command {
inline constexpr nexus::CommandId kLogin = 101;           /* user(2) password */
inline constexpr nexus::CommandId kLogout = 102;
}  // namespace command

using UserId = uint8_t;      /* two digits on the wire */

inline constexpr UserId kNobody = 0;
inline constexpr UserId kAdmin = 1;
inline constexpr UserId kMaxUserId = 99;

/* Granting this command ID grants all of them. */
inline constexpr nexus::CommandId kAll = nexus::kAuthWildcardCommandId;

inline constexpr size_t kUserIdLength = 2;
inline constexpr size_t kMinPasswordDigits = 4;
inline constexpr size_t kMaxPasswordDigits = 16;
inline constexpr size_t kMaxNameLength = 32;
inline constexpr std::chrono::seconds kDefaultIdleTimeout{30};
inline constexpr std::chrono::seconds kMaxIdleTimeout{65535};

/* Admin's password on a new or factory reset device. */
inline constexpr std::string_view kFactoryAdminPassword = "123456";
/* Saved data limit. NVS is small and rewrites the whole entry. */
inline constexpr size_t kMaxSavedBytes = 4000;

class PasswordHasher {
public:
    virtual ~PasswordHasher() = default;
    virtual std::string hash(std::string_view password) = 0;
    virtual bool matches(std::string_view password, std::string_view hash) = 0;
};

/* Where Auth keeps what must survive a restart. */
class AuthStorage {
public:
    virtual ~AuthStorage() = default;
    /* Empty if nothing has been saved. */
    virtual std::vector<uint8_t> load() = 0;
    /* All or nothing. */
    virtual bool save(const std::vector<uint8_t> &data) = 0;

    /* Each interface's idle timeout is its own setting. */
    virtual std::chrono::seconds load_timeout(nexus::InterfaceId interface) = 0;
    virtual bool save_timeout(nexus::InterfaceId interface, std::chrono::seconds timeout) = 0;
};

/* One user as written in an export or import. */
struct UserRecord {
    int id = 0;
    std::string name = {};
    std::string password = {};      /* "" for none */
    std::vector<int> commands = {};
};

/* Exports show this in place of a password, and imports refuse it. Passwords of
 * only zeros are never valid. */
inline constexpr std::string_view kRedactedPassword = "000000";

/* Monotonic time. */
using Clock = std::function<std::chrono::milliseconds()>;

/* 4 to 16 digits, not all zeros. */
bool valid_password(std::string_view digits);

/* Every name is stored as command mode can type it: uppercase letters and
 * digits. Lowercase letters are accepted and converted. Nothing if the name is
 * too long or has any other character. Empty is allowed. */
std::optional<std::string> standard_name(std::string_view name);

class Auth final : public nexus::Authorizer {
public:
    /* Loads what was saved. With nothing saved, or if it cannot be read, starts
     * from the factory defaults: nobody, and admin allowed everything with
     * kFactoryAdminPassword. */
    Auth(PasswordHasher &hasher, Clock clock, AuthStorage &storage);

    /* The users in saved data, with passwords redacted. Empty or unreadable
     * data gives the factory defaults, as Auth would use. */
    static std::vector<UserRecord> export_users(const std::vector<uint8_t> &saved);
    /* Data to save that replaces every user, or what is wrong. */
    static std::expected<std::vector<uint8_t>, std::string> import_users(
        const std::vector<UserRecord> &records, PasswordHasher &hasher);

    /* Users and permissions go back to the factory defaults and all sessions
     * end. Idle timeouts are settings, and are kept. */
    bool factory_reset();

    /* These, and set_idle_timeout(), return false and change nothing if the
     * request is not valid or cannot be saved. */
    bool create_user(UserId id, std::string_view name = {});
    bool remove_user(UserId id);    /* not nobody or admin; ends its sessions */
    bool set_password(UserId id, std::string_view digits);      /* not nobody */
    bool grant_command(UserId id, nexus::CommandId command);
    bool revoke_command(UserId id, nexus::CommandId command);
    /* The user with this name (any case) and password. Starts no session. */
    std::optional<UserId> verify(std::string_view name, std::string_view password);
    /* Whether the user, or nobody, has the permission. */
    bool has_permission(UserId id, nexus::CommandId command);

    bool user_exists(UserId id);
    /* Empty if the user has no name or does not exist. */
    std::string user_name(UserId id);

    bool login(nexus::InterfaceId interface, UserId id, std::string_view password);
    void end_session(nexus::InterfaceId interface);
    /* kNobody if logged out or timed out. */
    UserId current_user(nexus::InterfaceId interface);
    /* Zero means never. */
    bool set_idle_timeout(nexus::InterfaceId interface, std::chrono::seconds timeout);
    /* Read from storage each time, so changes made elsewhere apply at once. */
    std::chrono::seconds idle_timeout(nexus::InterfaceId interface) const;

    /* Whether the interface's user, or nobody, has the permission. Login and
     * logout are always allowed, whatever the permission lists say. An allowed
     * command also restarts the idle timer. */
    bool may_run(nexus::InterfaceId source, nexus::CommandId command) override;
    /* Restarts the idle timer of a session that has not timed out. */
    void keep_alive(nexus::InterfaceId source) override;
    bool take_timeout(nexus::InterfaceId source) override;

private:
    struct User {
        std::string name = {};
        std::string password_hash = {};  /* empty: cannot log in */
        std::set<nexus::CommandId> commands = {};
    };
    struct Session {
        UserId user = kNobody;
        std::chrono::milliseconds last_active{};
    };

    struct Data {
        std::map<UserId, User> users;
    };

    /* The factory users, with the admin password hashed by hasher_. */
    Data factory_data();
    static Data factory_data_with(std::string admin_hash);
    /* Names that are not empty must be unique, as people log in with them. */
    static bool name_taken(const Data &data, std::string_view name);
    /* Pick up saved data that something else changed, such as an import. All
     * sessions then end. */
    void refresh();
    static std::vector<uint8_t> encode(const Data &data);
    static bool decode(const std::vector<uint8_t> &bytes, Data &data);
    /* Save next, and only then start using it. */
    bool commit(Data next);
    User *find(UserId id);
    bool allowed(UserId id, nexus::CommandId command);

    PasswordHasher &hasher_;
    Clock clock_;
    AuthStorage &storage_;
    Data data_;
    std::vector<uint8_t> saved_;    /* what data_ came from */
    std::map<nexus::InterfaceId, Session> sessions_;
    std::set<nexus::InterfaceId> timed_out_;
};

}  // namespace auth
