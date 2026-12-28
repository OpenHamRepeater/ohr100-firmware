/* Turns command-mode text into a command ID, a target and arguments. */
#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

#include "command_types.hpp"

namespace nexus {

/* A failed CommandResult saying why, or the parsed value. */
template <typename T>
using Parsed = std::expected<T, CommandResult>;

struct ParsedCommand {
    CommandId id;
    std::string arguments;
};

/* A command's arguments split from the optional trailing interface digit. */
struct TrailingTarget {
    std::optional<InterfaceId> target;  /* nothing if not specified */
    std::string_view arguments;         /* without the target digit */
};

/* input is one complete command without the DTMF 'D'. Trailing CR/LF is
 * ignored, and text interfaces also have all spaces removed. */
Parsed<ParsedCommand> parse_command(InterfaceId source, std::string_view input);

/* For commands whose other arguments are exactly `width` long: one more digit
 * names the target. Fails on any other length or an invalid interface. The
 * result views into arguments. */
Parsed<TrailingTarget> parse_trailing_target(std::string_view arguments, size_t width);

/* Parse ASCII numbers to a uint32; leading zeros get removed. Exactly `width` (1 to 9) decimal digits, such as a config or user ID. */
std::optional<uint32_t> parse_digits(std::string_view text, size_t width);

/* Text sent as two-digit ASCII codes, 32 to 99. */
Parsed<std::string> decode_ascii(std::string_view encoded);

}  // namespace nexus
