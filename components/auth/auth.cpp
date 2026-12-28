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

Auth::Auth(PasswordHasher &hasher, Clock clock, UserStorage &storage)
    : hasher_(hasher), clock_(std::move(clock)), storage_(storage)
{
    const auto saved = storage_.load();
    if (saved.empty() || !decode(saved, data_)) {
        data_ = factory_data();
    }
}

Auth::Data Auth::factory_data()
{
    Data data;
    data.users[kNobody] = {.name = "nobody"};
    data.users[kAdmin] = {.name = "admin",
                          .password_hash = hasher_.hash(kFactoryAdminPassword),
                          .commands = {kAll}};
    return data;
}

bool Auth::commit(Data next)
{
    const auto bytes = encode(next);
    if (bytes.size() > kMaxSavedBytes || !storage_.save(bytes)) {
        return false;
    }
    data_ = std::move(next);
    return true;
}

bool Auth::factory_reset()
{
    if (!commit(factory_data())) {
        return false;
    }
    sessions_.clear();
    return true;
}

Auth::User *Auth::find(UserId id)
{
    const auto it = data_.users.find(id);
    return it == data_.users.end() ? nullptr : &it->second;
}

bool Auth::create_user(UserId id, std::string_view name)
{
    if (id > kMaxUserId || name.size() > kMaxNameLength || user_exists(id)) {
        return false;
    }
    Data next = data_;
    next.users[id] = {.name = std::string(name)};
    return commit(std::move(next));
}

bool Auth::remove_user(UserId id)
{
    // make sure user is valid to delete
    if (id == kNobody || id == kAdmin || !user_exists(id)) {
        return false;
    }
    // Remove user
    Data next = data_;
    next.users.erase(id);
    if (!commit(std::move(next))) {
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
    Data next = data_;
    next.users[id].password_hash = hasher_.hash(digits);
    return !next.users[id].password_hash.empty() && commit(std::move(next));
}

bool Auth::grant_command(UserId id, nexus::CommandId command)
{
    if (!user_exists(id) || command > nexus::kMaxCommandId) {
        return false;
    }
    Data next = data_;
    next.users[id].commands.insert(command);
    return commit(std::move(next));
}

bool Auth::revoke_command(UserId id, nexus::CommandId command)
{
    Data next = data_;
    const auto user = next.users.find(id);
    if (user == next.users.end() || user->second.commands.erase(command) == 0) {
        return false;
    }
    return commit(std::move(next));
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

bool Auth::set_idle_timeout(nexus::InterfaceId interface, std::chrono::seconds timeout)
{
    if (!nexus::is_valid_interface(interface) || timeout.count() < 0 ||
        timeout > kMaxIdleTimeout) {
        return false;
    }
    Data next = data_;
    next.timeouts[interface] = timeout;
    return commit(std::move(next));
}

std::chrono::seconds Auth::idle_timeout(nexus::InterfaceId interface) const
{
    const auto it = data_.timeouts.find(interface);
    return it == data_.timeouts.end() ? kDefaultIdleTimeout : it->second;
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
