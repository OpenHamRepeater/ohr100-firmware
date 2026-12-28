#include "auth.hpp"

#include <algorithm>

namespace auth {
namespace {

bool valid_password(std::string_view digits)
{
    return digits.size() >= kMinPasswordDigits && digits.size() <= kMaxPasswordDigits &&
           std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; });
}

}  // namespace

Auth::Auth(PasswordHasher &hasher, Clock clock) : hasher_(hasher), clock_(std::move(clock))
{
    users_[kNobody] = {.name = "nobody"};
    users_[kAdmin] = {.name = "admin", .commands = {kAll}};
}

Auth::User *Auth::find(UserId id)
{
    const auto it = users_.find(id);
    return it == users_.end() ? nullptr : &it->second;
}

bool Auth::create_user(UserId id, std::string_view name)
{
    if (id > kMaxUserId || name.size() > kMaxNameLength) {
        return false;
    }
    return users_.try_emplace(id, User{.name = std::string(name)}).second;
}

bool Auth::remove_user(UserId id)
{
    // remove the user (fail if trying to delete nobody or admin)
    if (id == kNobody || id == kAdmin || users_.erase(id) == 0) {
        return false;
    }
    // clear any active sessions for this user
    std::erase_if(sessions_, [id](const auto &entry) { return entry.second.user == id; });
    return true;
}

bool Auth::set_password(UserId id, std::string_view digits)
{
    User *user = find(id);
    if (!user || id == kNobody || !valid_password(digits)) {
        return false;
    }
    user->password_hash = hasher_.hash(digits);
    return true;
}

bool Auth::grant_command(UserId id, nexus::CommandId command)
{
    User *user = find(id);
    if (!user || command > nexus::kMaxCommandId) {
        return false;
    }
    user->commands.insert(command);
    return true;
}

bool Auth::revoke_command(UserId id, nexus::CommandId command)
{
    User *user = find(id);
    return user && user->commands.erase(command) != 0;
}

bool Auth::login(nexus::InterfaceId interface, UserId id, std::string_view password)
{
    const User *user = find(id);
    /* A failed attempt leaves any existing session alone. */
    if (!nexus::is_valid_interface(interface) || !user || user->password_hash.empty() ||
        !hasher_.matches(password, user->password_hash)) {
        return false;
    }
    sessions_[interface] = {id, clock_()};
    return true;
}

void Auth::end_session(nexus::InterfaceId interface)
{
    sessions_.erase(interface);
}

UserId Auth::current_user(nexus::InterfaceId interface)
{
    const auto it = sessions_.find(interface);
    if (it == sessions_.end()) {
        return kNobody;
    }
    const auto timeout = idle_timeout(interface);
    if (timeout.count() != 0 && clock_() - it->second.last_active >= timeout) {
        sessions_.erase(it);
        return kNobody;
    }
    return it->second.user;
}

void Auth::set_idle_timeout(nexus::InterfaceId interface, std::chrono::seconds timeout)
{
    timeouts_[interface] = timeout;
}

std::chrono::seconds Auth::idle_timeout(nexus::InterfaceId interface) const
{
    const auto it = timeouts_.find(interface);
    return it == timeouts_.end() ? kDefaultIdleTimeout : it->second;
}

bool Auth::allowed(UserId id, nexus::CommandId command)
{
    const User *user = find(id);
    return user && (user->commands.contains(kAll) || user->commands.contains(command));
}

bool Auth::may_run(nexus::InterfaceId source, nexus::CommandId command)
{
    const UserId user = current_user(source);
    // always allow login and logout commands. Check if the user or Nobody can run the command
    const bool ok = command == command::kLogin || command == command::kLogout ||
                    allowed(user, command) || allowed(kNobody, command);
    if (ok && user != kNobody) {
        sessions_[source].last_active = clock_();
    }
    return ok;
}

}  // namespace auth
