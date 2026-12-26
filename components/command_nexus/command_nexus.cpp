#include "command_nexus.hpp"

#include <algorithm>
#include <utility>

#include "interface_id.hpp"

namespace nexus {

Nexus::Nexus(InterfaceId interface_id, const CommandRegistry &registry,
             SharedCommandQueue &queue, AuthorizationHandler authorize,
             CompletionHandler completion)
    : interface_id_(interface_id),
      registry_(registry),
      queue_(queue),
      authorize_(std::move(authorize)),
      completion_(std::move(completion))
{
}

AdmissionResult Nexus::reject(ErrorCode code, std::string message) const
{
    return {.accepted = false,
            .result = CommandResult::failure(code, std::move(message))};
}

AdmissionResult Nexus::enqueue(CommandId permission_id, CommandHandler handler,
                               std::string arguments)
{
    if (!authorize_) {
        return reject(ErrorCode::NotAuthorized,
                      "Authorization service is unavailable");
    }

    /* This check intentionally happens before queue admission. Login/logout
     * remain ordinary FIFO commands; the accepted session-state race is part
     * of the current design and is documented in the implementation plan. */
    const CommandResult authorization = authorize_(interface_id_, permission_id);
    if (!authorization.ok()) {
        return {.accepted = false, .result = authorization};
    }

    QueuedCommand command{
        .interface_id = interface_id_,
        .command_id = permission_id,
        .arguments = std::move(arguments),
        .handler = std::move(handler),
        .completion = completion_,
    };
    CommandResult queued = queue_.enqueue(std::move(command));
    if (!queued.ok()) {
        return {.accepted = false, .result = std::move(queued)};
    }
    return {.accepted = true, .result = CommandResult::success()};
}

AdmissionResult Nexus::submit(std::string_view input)
{
    if (interface_id_ == 0) {
        return reject(ErrorCode::InvalidState, "Interface ID 0 is not valid");
    }

    if (mode_ == Mode::Command) {
        if (input.size() < 3) {
            return reject(ErrorCode::InvalidArgument,
                          "Command must start with a three-digit command ID");
        }
        const std::string_view id_text = input.substr(0, 3);
        if (!std::ranges::all_of(id_text, [](unsigned char c) {
                return c >= '0' && c <= '9';
            })) {
            return reject(ErrorCode::InvalidArgument,
                          "Command ID must contain three decimal digits");
        }

        const CommandId id = static_cast<CommandId>(
            (id_text[0] - '0') * 100 + (id_text[1] - '0') * 10 + (id_text[2] - '0'));
        if (id == kAuthWildcardCommandId) {
            return reject(ErrorCode::UnknownCommand,
                          "Command 000 is reserved and cannot be invoked");
        }

        const auto registration = registry_.find_command(id);
        if (!registration) {
            return reject(ErrorCode::UnknownCommand,
                          "Unknown command ID " + std::string(id_text));
        }

        std::string arguments;
        const std::string_view encoded_arguments = input.substr(3);
        if (is_radio_interface(interface_id_)) {
            const CommandResult decoded = decode_dtmf_ascii(encoded_arguments, arguments);
            if (!decoded.ok()) {
                return {.accepted = false, .result = decoded};
            }
        } else {
            arguments.assign(encoded_arguments);
        }
        return enqueue(id, registration->handler, std::move(arguments));
    }

    if (!is_text_interface(interface_id_)) {
        return reject(ErrorCode::InvalidState,
                      "CLI mode is only available on text interfaces");
    }

    const auto match = registry_.find_cli_command(input);
    if (!match) {
        return reject(ErrorCode::UnknownCommand, "Unknown CLI command");
    }
    return enqueue(match->permission_id, match->handler, match->arguments);
}

CommandResult Nexus::set_mode(Mode mode)
{
    if (mode == Mode::Cli && !is_text_interface(interface_id_)) {
        return CommandResult::failure(ErrorCode::InvalidState,
                                      "CLI mode is only available on text interfaces");
    }
    mode_ = mode;
    return CommandResult::success();
}

CommandResult decode_dtmf_ascii(std::string_view encoded, std::string &decoded)
{
    if ((encoded.size() % 2) != 0) {
        return CommandResult::failure(ErrorCode::InvalidArgument,
                                      "DTMF text arguments must contain digit pairs");
    }

    std::string result;
    result.reserve(encoded.size() / 2);
    for (size_t i = 0; i < encoded.size(); i += 2) {
        const char high = encoded[i];
        const char low = encoded[i + 1];
        if (high < '0' || high > '9' || low < '0' || low > '9') {
            return CommandResult::failure(ErrorCode::InvalidArgument,
                                          "DTMF text arguments must contain decimal digits");
        }
        const unsigned value = static_cast<unsigned>(high - '0') * 10u +
                               static_cast<unsigned>(low - '0');
        /* Two decimal digits cannot represent ASCII above 99. */
        if (value < 32 || value > 99) {
            return CommandResult::failure(ErrorCode::InvalidArgument,
                                          "DTMF character code must be printable ASCII 32-99");
        }
        result += static_cast<char>(value);
    }

    decoded = std::move(result);
    return CommandResult::success();
}

}  // namespace nexus
