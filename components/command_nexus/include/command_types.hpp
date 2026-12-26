#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace nexus {

using InterfaceId = uint8_t;
using CommandId = uint16_t;

inline constexpr CommandId kAuthWildcardCommandId = 0;
inline constexpr CommandId kMaxCommandId = 999;

enum class ErrorCode : uint8_t {
    None = 0,
    Busy = 1,
    UnknownCommand = 2,
    NotAuthorized = 3,
    InvalidArgument = 4,
    InvalidState = 5,
    InternalError = 6,
};

struct CommandResult {
    uint8_t errorCode = static_cast<uint8_t>(ErrorCode::None);
    std::string message;

    [[nodiscard]] bool ok() const noexcept
    {
        return errorCode == static_cast<uint8_t>(ErrorCode::None);
    }

    static CommandResult success(std::string message = {})
    {
        return {.errorCode = static_cast<uint8_t>(ErrorCode::None),
                .message = std::move(message)};
    }

    static CommandResult failure(ErrorCode code, std::string message)
    {
        return {.errorCode = static_cast<uint8_t>(code), .message = std::move(message)};
    }
};

/* The interface ID is deliberately the first handler argument. */
using CommandHandler =
    std::function<CommandResult(InterfaceId interface_id, std::string_view arguments)>;

using AuthorizationHandler =
    std::function<CommandResult(InterfaceId interface_id, CommandId command_id)>;

using CompletionHandler =
    std::function<void(InterfaceId interface_id, const CommandResult &result)>;

struct AdmissionResult {
    bool accepted = false;
    CommandResult result;
};

enum class Mode : uint8_t {
    Command,
    Cli,
};

}  // namespace nexus
