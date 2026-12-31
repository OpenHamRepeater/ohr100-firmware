#include "builtin_commands.hpp"

#include "cli_output.hpp"

namespace nexus {
namespace {

CommandResult no_arguments_expected()
{
    return CommandResult::failure(ErrorCode::InvalidArgument, "Expected no arguments");
}

}  // namespace

bool register_builtin_commands(CommandRegistry &registry, EnterCli enter_cli)
{
    bool ok = registry.add({kHealthcheckCommandId, "healthcheck",
                            [](InterfaceId, std::string_view args) {
                                return args.empty()
                                           ? CommandResult::success("Controller Active")
                                           : no_arguments_expected();
                            }}) == RegisterError::None;

    ok &= registry.add({kCliModeCommandId, "switch to CLI mode",
                        [enter_cli](InterfaceId source, std::string_view args) {
                            if (!args.empty()) {
                                return no_arguments_expected();
                            }
                            if (!enter_cli(source)) {
                                return CommandResult::failure(ErrorCode::InvalidState,
                                                              "No CLI mode here");
                            }
                            return CommandResult::success("CLI mode, type exit to leave");
                        }}) == RegisterError::None;

    /* The registry outlives its handlers, so the reference stays valid. */
    ok &= registry.add_cli(
              "help",
              [&registry](InterfaceId, std::string_view args) {
                  /* The prefix also matches words such as "helpasdf". */
                  if (!args.empty() && args.front() != ' ' && args.front() != '\t') {
                      return CommandResult::failure(ErrorCode::UnknownCommand,
                                                    "Unknown command, type help");
                  }
                  std::string help = registry.cli_help(cli::trim(args));
                  if (help.empty()) {
                      return CommandResult::failure(ErrorCode::InvalidArgument,
                                                    "No help for that, type help");
                  }
                  return CommandResult::success(std::move(help));
              },
              // TODO create a AllAllowed alias for std::nullopt and use it here
              {"help [command]"}, std::nullopt) == CliRegisterError::None;
    return ok;
}

}  // namespace nexus
