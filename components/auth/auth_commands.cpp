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
    const auto user = nexus::parse_digits(args.substr(0, 2), 2);// TODO use kUserIdLength instead of 2
    return user ? std::optional<UserId>(*user) : std::nullopt;
}

/* command(3) user(2) */
template <typename Change>
CommandResult change_permission(std::string_view args, Change change)
{
    if (args.size() != 5) {
        return bad_argument();
    }
    const auto item = nexus::parse_digits(args.substr(0, 3), 3); // TODO create a constant with 3 as the length of command IDs and use if for 3 here
    const auto user = nexus::parse_digits(args.substr(3), 2); // TODO use kUserIdLength instead of 2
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
            //                       interface, userID, password
            if (!user || !auth.login(source, *user, args.substr(2))) { // TODO use kUserIdLength instead of 2
                /* Same answer whether the user or the password was wrong. */
                return CommandResult::failure(ErrorCode::NotAuthorized, "Login failed");
            }
            return CommandResult::success("Logged in"); // TODO add the user ID to the returned message
        });
    add(command::kLogout, "logout",
        [&auth](InterfaceId source, std::string_view args) {
            if (!args.empty()) {
                return bad_argument();
            }
            auth.end_session(source);
            return CommandResult::success("Logged out");
        });
    add(command::kCreateUser, "create user",
        [&auth](InterfaceId, std::string_view args) {
            const auto user = leading_user(args);
            if (!user) {
                return bad_argument();
            }
            const auto name = nexus::decode_ascii(args.substr(2));
            if (!name) {
                return name.error();
            }
            return done(auth.create_user(*user, *name), "User created");
        });
    add(command::kRemoveUser, "remove user",
        [&auth](InterfaceId, std::string_view args) {
            const auto user = nexus::parse_digits(args, 2); // TODO use kUserIdLength instead of 2
            return done(user && auth.remove_user(*user), "User removed");
        });
    add(command::kSetPassword, "set password",
        [&auth](InterfaceId, std::string_view args) {
            const auto user = leading_user(args);
            return done(user && auth.set_password(*user, args.substr(2)), "Password set"); // TODO use kUserIdLength instead of 2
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
                /* Without this, one command could lock everyone out. */
                if (user == kNobody && (item == command::kLogin || item == command::kLogout)) {
                    return false;
                }
                return auth.revoke_command(user, item);
            });
        });
    // TODO is this needed?
    add(command::kCanRun, "can I run command",
        [&auth](InterfaceId source, std::string_view args) {
            const auto item = nexus::parse_digits(args, 3);
            if (!item) {
                return bad_argument();
            }
            return CommandResult::success(auth.may_run(source, *item) ? "Yes" : "No");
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
            auth.set_idle_timeout(parsed->target.value_or(source),
                                  std::chrono::seconds(*tens * 10));
            return CommandResult::success("Timeout set");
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

    // TODO remove this and just make auth.may_run always return true for login and logout
    // no matter what permissions get stored, make sure nobody can always login and logout
    ok &= auth.grant_command(kNobody, command::kLogin);
    ok &= auth.grant_command(kNobody, command::kLogout);
    return ok;
}

}  // namespace auth
