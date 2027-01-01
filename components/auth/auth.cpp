#include "auth.hpp"

#include <algorithm>

namespace auth {

bool valid_password(std::string_view digits)
{
    /* valid password must:
     * be within min and max number of digits
     * consist of characters `0` through `9`
     * not be all `0`
    */
    return digits.size() >= kMinPasswordDigits && digits.size() <= kMaxPasswordDigits &&
           std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; }) &&
           digits.find_first_not_of('0') != std::string_view::npos;
}

std::optional<std::string> standard_name(std::string_view name)
{
    if (name.size() > kMaxNameLength) {
        return std::nullopt;
    }
    std::string result;
    for (char c : name) {
        // to uppercase
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
        // if it is not a number or uppercase letter, fail
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
            return std::nullopt;
        }
        result += c;
    }
    return result;
}

Auth::Auth(PasswordHasher &hasher, Clock clock, AuthStorage &storage)
    : hasher_(hasher), clock_(std::move(clock)), storage_(storage)
{
    saved_ = storage_.load();
    if (saved_.empty() || !decode(saved_, data_)) {
        data_ = factory_data();
    }
}

// TODO this seems really expensive. We should only need to load from config_store on boot and then update config_store and in-memory data on an import
void Auth::refresh()
{
    auto saved = storage_.load();
    if (saved == saved_) {
        return;
    }
    if (saved.empty() || !decode(saved, data_)) {
        data_ = factory_data();
    }
    saved_ = std::move(saved);
    sessions_.clear();
}

Auth::Data Auth::factory_data()
{
    return factory_data_with(hasher_.hash(kFactoryAdminPassword));
}

Auth::Data Auth::factory_data_with(std::string admin_hash)
{
    Data data;
    data.users[kNobody] = {.name = "NOBODY"};
    data.users[kAdmin] = {.name = "ADMIN",
                          .password_hash = std::move(admin_hash),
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
    saved_ = bytes;
    return true;
}

bool Auth::factory_reset()
{
    refresh();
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

bool Auth::user_exists(UserId id)
{
    refresh();
    return data_.users.contains(id);
}

std::string Auth::user_name(UserId id)
{
    refresh();
    const User *user = find(id);
    return user ? user->name : std::string();
}

std::optional<UserId> Auth::verify(std::string_view name, std::string_view password)
{
    refresh();
    const auto standard = standard_name(name);
    if (!standard || standard->empty()) {
        return std::nullopt;
    }
    /* Names are unique, so at most one user needs the (slow) password check. */
    for (const auto &[id, user] : data_.users) {
        if (user.name == *standard) {
            if (!user.password_hash.empty() && hasher_.matches(password, user.password_hash)) {
                return id;
            }
            break;
        }
    }
    return std::nullopt;
}

bool Auth::has_permission(UserId id, nexus::CommandId command)
{
    refresh();
    return allowed(id, command) || allowed(kNobody, command);
}

bool Auth::name_taken(const Data &data, std::string_view name)
{
    return !name.empty() && std::ranges::any_of(data.users, [name](const auto &entry) {
        return entry.second.name == name;
    });
}

bool Auth::create_user(UserId id, std::string_view name)
{
    const auto standard = standard_name(name);
    if (id > kMaxUserId || !standard || user_exists(id) || name_taken(data_, *standard)) {
        return false;
    }
    Data next = data_;
    next.users[id] = {.name = *standard};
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
    refresh();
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
    refresh();
    Data next = data_;
    const auto user = next.users.find(id);
    if (user == next.users.end() || user->second.commands.erase(command) == 0) {
        return false;
    }
    return commit(std::move(next));
}

bool Auth::login(nexus::InterfaceId interface, UserId id, std::string_view password)
{
    refresh();
    const User *user = find(id);
    /* A failed attempt leaves any existing session alone. */
    if (!nexus::is_valid_interface(interface) || !user || user->password_hash.empty() ||
        !hasher_.matches(password, user->password_hash)) {
        return false;
    }
    sessions_[interface] = {id, clock_()};
    timed_out_.erase(interface);
    return true;
}

void Auth::end_session(nexus::InterfaceId interface)
{
    sessions_.erase(interface);
    timed_out_.erase(interface);
}

UserId Auth::current_user(nexus::InterfaceId interface)
{
    refresh();
    const auto it = sessions_.find(interface);
    if (it == sessions_.end()) {
        return kNobody;
    }
    const auto timeout = idle_timeout(interface);
    if (timeout.count() != 0 && clock_() - it->second.last_active >= timeout) {
        sessions_.erase(it);
        timed_out_.insert(interface);   /* for take_timeout() to report */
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
    return storage_.save_timeout(interface, timeout);
}

std::chrono::seconds Auth::idle_timeout(nexus::InterfaceId interface) const
{
    return storage_.load_timeout(interface);
}

bool Auth::allowed(UserId id, nexus::CommandId command)
{
    const User *user = find(id);
    return user && (user->commands.contains(kAll) || user->commands.contains(command));
}

void Auth::keep_alive(nexus::InterfaceId source)
{
    /* Called for every line typed, so no refresh(), which reads every user.
     * The next permission check does that, and ends stale sessions. */
    const auto it = sessions_.find(source);
    if (it == sessions_.end()) {
        return;
    }
    const auto timeout = idle_timeout(source);
    if (timeout.count() == 0 || clock_() - it->second.last_active < timeout) {
        it->second.last_active = clock_();
    }
}

bool Auth::take_timeout(nexus::InterfaceId source)
{
    if (timed_out_.erase(source) != 0) {
        return true;
    }
    /* Polled while idle, so no refresh(), which reads every user. */
    const auto it = sessions_.find(source);
    if (it == sessions_.end()) {
        return false;
    }
    const auto timeout = idle_timeout(source);
    if (timeout.count() == 0 || clock_() - it->second.last_active < timeout) {
        return false;
    }
    sessions_.erase(it);
    return true;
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
