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

class PasswordHasher {
public:
    virtual ~PasswordHasher() = default;
    virtual std::string hash(std::string_view password) = 0;
    virtual bool matches(std::string_view password, std::string_view hash) = 0;
};

/* Monotonic time. */
using Clock = std::function<std::chrono::milliseconds()>;

class Auth final : public nexus::Authorizer {
public:
    /* Starts with nobody, and admin allowed everything but with no password,
     * so admin cannot log in until one is set. */
    Auth(PasswordHasher &hasher, Clock clock);

    /* These return false, changing nothing, if the request is not valid. */
    bool create_user(UserId id, std::string_view name = {});
    bool remove_user(UserId id);    /* not nobody or admin; ends its sessions */
    bool set_password(UserId id, std::string_view digits);      /* not nobody */
    bool grant_command(UserId id, nexus::CommandId command);
    bool revoke_command(UserId id, nexus::CommandId command);
    bool user_exists(UserId id) const { return users_.contains(id); }

    bool login(nexus::InterfaceId interface, UserId id, std::string_view password);
    void end_session(nexus::InterfaceId interface);
    /* kNobody if logged out or timed out. */
    UserId current_user(nexus::InterfaceId interface);
    /* Zero means never. */
    void set_idle_timeout(nexus::InterfaceId interface, std::chrono::seconds timeout);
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

    User *find(UserId id);
    bool allowed(UserId id, nexus::CommandId command);

    PasswordHasher &hasher_;
    Clock clock_;
    std::map<UserId, User> users_;
    std::map<nexus::InterfaceId, Session> sessions_;
    std::map<nexus::InterfaceId, std::chrono::seconds> timeouts_;
};

}  // namespace auth
