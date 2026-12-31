#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "interface_id.hpp"

namespace nexus {

using CommandId = uint16_t;

/* 000-099 are permissions only and can never be registered. */
inline constexpr CommandId kAuthWildcardCommandId = 0;       /* every command */
inline constexpr CommandId kOtherInterfaceCommandId = 1;     /* target another interface */

/* What CLI mode and the REST API require. */
namespace permission {
inline constexpr CommandId kCliRead = 2;
inline constexpr CommandId kCliWrite = 3;
inline constexpr CommandId kRestRead = 4;
inline constexpr CommandId kRestWrite = 5;
}  // namespace permission

inline constexpr CommandId kFirstOrdinaryCommandId = 100;
inline constexpr CommandId kMaxCommandId = 999;
inline constexpr size_t kCommandIdDigits = 3;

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

    bool ok() const noexcept { return errorCode == static_cast<uint8_t>(ErrorCode::None); }

    static CommandResult success(std::string message = {})
    {
        return {static_cast<uint8_t>(ErrorCode::None), std::move(message)};
    }
    static CommandResult failure(ErrorCode code, std::string message)
    {
        return {static_cast<uint8_t>(code), std::move(message)};
    }
};

}  // namespace nexus
