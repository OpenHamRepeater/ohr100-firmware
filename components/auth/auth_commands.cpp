#include "auth_commands.hpp"

#include <format>

namespace auth {
namespace {

using nexus::CommandResult;
using nexus::ErrorCode;
using nexus::InterfaceId;

CommandResult bad_argument()
{
    return CommandResult::failure(ErrorCode::InvalidArgument, "Invalid argument");
}

CommandResult done(bool ok, const char *message)
{
    return ok ? CommandResult::success(message) : bad_argument();
}

inline constexpr size_t kTimeoutWidth = 3;

/* get_target_interface for arguments of a fixed width. It shares its parser
 * with the handlers, so both always see the same interface. */
template <size_t Width>
std::optional<InterfaceId> target_after(std::string_view args)
{
    const auto parsed = nexus::parse_trailing_target(args, Width);
    return parsed ? parsed->target : std::nullopt;
}

/* The two shapes most of these take: user(2), then the rest. */
std::optional<UserId> leading_user(std::string_view args)
{
    const auto user = nexus::parse_digits(args.substr(0, kUserIdLength), kUserIdLength);
    return user ? std::optional<UserId>(*user) : std::nullopt;
}

/* user(2) command(3) */
template <typename Change>
CommandResult change_permission(std::string_view args, Change change)
{
    if (args.size() != nexus::kCommandIdDigits + kUserIdLength) {
        return bad_argument();
    }
    const auto user = leading_user(args);
    const auto item = nexus::parse_digits(args.substr(kUserIdLength), nexus::kCommandIdDigits);
    return done(item && user && change(*user, *item), "Permission updated");
}

}  // namespace

bool register_commands(nexus::CommandRegistry &registry, Auth &auth)
{
    bool ok = true;
    const auto add = [&](nexus::CommandId id, const char *name, nexus::CommandHandler handler,
                         nexus::GetTargetInterface target = {}) {
        ok &= registry.add({id, name, std::move(handler), std::move(target)}) ==
              nexus::RegisterError::None;
    };

    add(command::kLogin, "login",
        [&auth](InterfaceId source, std::string_view args) {
            const auto user = leading_user(args);
            if (!user || !auth.login(source, *user, args.substr(kUserIdLength))) {
                /* Same answer whether the user or the password was wrong. */
                return CommandResult::failure(ErrorCode::NotAuthorized, "Login failed");
            }
            return CommandResult::success(std::format("Logged in as {:02}", *user));
        });
    add(command::kLogout, "logout",
        [&auth](InterfaceId source, std::string_view args) {
            if (!args.empty()) {
                return bad_argument();
            }
            auth.end_session(source);
            return CommandResult::success("Logged out");
        });
    add(command::kWhoami, "whoami",
        [&auth](InterfaceId source, std::string_view args) {
            if (!args.empty()) {
                return bad_argument();
            }
            const UserId user = auth.current_user(source);
            const std::string name = auth.user_name(user);
            return CommandResult::success(
                std::format("{:02}{}{}", user, name.empty() ? "" : " ", name));
        });
    add(command::kCreateUser, "create user",
        [&auth](InterfaceId, std::string_view args) {
            const auto user = leading_user(args);
            if (!user) {
                return bad_argument();
            }
            const auto name = nexus::decode_ascii(args.substr(kUserIdLength));
            if (!name) {
                return name.error();
            }
            return done(auth.create_user(*user, *name), "User created");
        });
    add(command::kRemoveUser, "remove user",
        [&auth](InterfaceId, std::string_view args) {
            const auto user = nexus::parse_digits(args, kUserIdLength);
            return done(user && auth.remove_user(*user), "User removed");
        });
    add(command::kSetPassword, "set password",
        [&auth](InterfaceId, std::string_view args) {
            const auto user = leading_user(args);
            return done(user && auth.set_password(*user, args.substr(kUserIdLength)), "Password set");
        });
    add(command::kGrantCommand, "allow command",
        [&auth](InterfaceId, std::string_view args) {
            return change_permission(args, [&](UserId user, uint16_t item) {
                return auth.grant_command(user, item);
            });
        });
    add(command::kRevokeCommand, "disallow command",
        [&auth](InterfaceId, std::string_view args) {
            return change_permission(args, [&](UserId user, uint16_t item) {
                return auth.revoke_command(user, item);
            });
        });
    add(command::kSetIdleTimeout, "set login idle timeout",
        [&auth](InterfaceId source, std::string_view args) {
            const auto parsed = nexus::parse_trailing_target(args, kTimeoutWidth);
            if (!parsed) {
                return parsed.error();
            }
            const auto tens = nexus::parse_digits(parsed->arguments, kTimeoutWidth);
            if (!tens) {
                return bad_argument();
            }
            return done(auth.set_idle_timeout(parsed->target.value_or(source),
                                              std::chrono::seconds(*tens * 10)),
                        "Timeout set");
        },
        target_after<kTimeoutWidth>);
    add(command::kGetIdleTimeout, "get login idle timeout",
        [&auth](InterfaceId source, std::string_view args) {
            const auto parsed = nexus::parse_trailing_target(args, 0);
            if (!parsed) {
                return parsed.error();
            }
            const auto timeout = auth.idle_timeout(parsed->target.value_or(source));
            return CommandResult::success(std::format("{}", timeout.count() / 10));
        },
        target_after<0>);

    return ok;
}

}  // namespace auth
