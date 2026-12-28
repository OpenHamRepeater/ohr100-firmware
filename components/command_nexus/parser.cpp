#include "command_parser.hpp"

#include <algorithm>

namespace nexus {
namespace {

std::unexpected<CommandResult> invalid(std::string message)
{
    return std::unexpected(
        CommandResult::failure(ErrorCode::InvalidArgument, std::move(message)));
}

}  // namespace

std::optional<uint32_t> parse_digits(std::string_view text, size_t width)
{
    if (width == 0 || width > 9 || text.size() != width) {
        return std::nullopt;
    }
    uint32_t value = 0;
    for (const char c : text) {
        // If the char is not a number, return null
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = value * 10 + (c - '0');
    }
    return value;
}

Parsed<ParsedCommand> parse_command(InterfaceId source, std::string_view input)
{
    // strip trailing newlines
    while (!input.empty() && (input.back() == '\r' || input.back() == '\n')) {
        input.remove_suffix(1);
    }
    // remove spaces
    std::string text(input);
    if (is_text_interface(source)) {
        std::erase(text, ' ');
    }

    // parse command ID (first 3 characters) to int
    const auto id = parse_digits(std::string_view(text).substr(0, kCommandIdDigits),
                                 kCommandIdDigits);
    if (!id) {
        return invalid("Command must start with a 3 digit ID");
    }
    if (*id < kFirstOrdinaryCommandId) {
        return std::unexpected(
            CommandResult::failure(ErrorCode::UnknownCommand, "Reserved command ID"));
    }
    text.erase(0, kCommandIdDigits);
    return ParsedCommand{static_cast<CommandId>(*id), std::move(text)};
}

Parsed<TrailingTarget> parse_trailing_target(std::string_view arguments, size_t width)
{
    if (arguments.size() == width) {
        return TrailingTarget{std::nullopt, arguments};
    }
    if (arguments.size() != width + 1) {
        return invalid("Wrong argument length");
    }
    const auto digit = parse_digits(arguments.substr(width), 1);
    if (!digit || !is_valid_interface(static_cast<InterfaceId>(*digit))) {
        return invalid("Invalid interface ID");
    }
    return TrailingTarget{static_cast<InterfaceId>(*digit), arguments.substr(0, width)};
}

Parsed<std::string> decode_ascii(std::string_view encoded)
{
    if (encoded.size() % 2 != 0) {
        return invalid("Text needs two digits per character");
    }
    std::string text;
    text.reserve(encoded.size() / 2);
    for (size_t i = 0; i < encoded.size(); i += 2) {
        const auto code = parse_digits(encoded.substr(i, 2), 2);
        if (!code || *code < 32) {
            return invalid("Text codes must be 32 to 99");
        }
        text += static_cast<char>(*code);
    }
    return text;
}

}  // namespace nexus
