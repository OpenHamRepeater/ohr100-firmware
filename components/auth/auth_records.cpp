/* Users to and from the records used in export and import. */
#include "auth.hpp"

#include <format>

namespace auth {

std::vector<UserRecord> Auth::export_users(const std::vector<uint8_t> &saved)
{
    Data data;
    if (saved.empty() || !decode(saved, data)) {
        data = factory_data("set");     /* any hash: it is only redacted */
    }
    std::vector<UserRecord> records;
    for (const auto &[id, user] : data.users) {
        records.push_back(
            {.id = id,
             .name = user.name,
             .password = user.password_hash.empty() ? "" : std::string(kRedactedPassword),
             .commands = {user.commands.begin(), user.commands.end()}});
    }
    return records;
}

std::expected<std::vector<uint8_t>, std::string> Auth::import_users(
    const std::vector<UserRecord> &records, PasswordHasher &hasher)
{
    const auto fail = [](std::string why) { return std::unexpected(std::move(why)); };

    Data data;
    for (const UserRecord &record : records) {
        if (record.id < 0 || record.id > kMaxUserId) {
            return fail("user IDs are 0 to 99");
        }
        const auto id = static_cast<UserId>(record.id);
        const auto wrong = [&](const char *why) {
            return fail(std::format("user {} {}", record.id, why));
        };
        if (data.users.contains(id)) {
            return wrong("appears twice");
        }
        User user;
        const auto name = standard_name(record.name);
        if (!name) {
            return wrong("needs a name of up to 32 letters and digits");
        }
        if (name_taken(data, *name)) {
            return wrong("has the same name as another user");
        }
        user.name = *name;
        if (!record.password.empty()) {
            if (record.password.find_first_not_of('0') == std::string::npos) {
                return wrong("needs a password: all zeros means redacted");
            }
            if (id == kNobody || !valid_password(record.password)) {
                return wrong("has a password that is not allowed");
            }
            user.password_hash = hasher.hash(record.password);
            if (user.password_hash.empty()) {
                return wrong("password could not be hashed");
            }
        }
        for (const int command : record.commands) {
            if (command < 0 || command > nexus::kMaxCommandId) {
                return wrong("has a command ID outside 0 to 999");
            }
            user.commands.insert(static_cast<nexus::CommandId>(command));
        }
        data.users[id] = std::move(user);
    }
    if (!data.users.contains(kNobody)) {
        return fail("user 0 (nobody) is required");
    }
    if (!data.users.contains(kAdmin) || data.users[kAdmin].password_hash.empty()) {
        return fail("user 1 (admin) is required, with a password");
    }
    auto bytes = encode(data);
    if (bytes.size() > kMaxSavedBytes) {
        return fail("too much to save");
    }
    return bytes;
}

}  // namespace auth
