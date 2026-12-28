/*
 * Users, permissions and login sessions. Held in memory only for now.
 *
 * Not thread safe: call it with the nexus ExecutionLock held, including
 * end_session() when a transport disconnects.
 */
#pragma once

#include <chrono>
#include <functional>
#include <map>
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

/* Monotonic time. */
using Clock = std::function<std::chrono::milliseconds()>;

class Auth final : public nexus::Authorizer {
public:
    /* Loads what was saved. With nothing saved, or if it cannot be read, starts
     * from the factory defaults: nobody, and admin allowed everything with
     * kFactoryAdminPassword. */
    Auth(PasswordHasher &hasher, Clock clock, AuthStorage &storage);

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
    bool user_exists(UserId id) const { return data_.users.contains(id); }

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

    Data factory_data();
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
    std::map<nexus::InterfaceId, Session> sessions_;
};

}  // namespace auth
