#include <charconv>
#include <string>
#include <string_view>
#include <utility>

#include "cli_output.hpp"
#include "coredump.hpp"
#include "diagnostics.hpp"
#include "ipv4.hpp"
#include "log_forward.hpp"

namespace diagnostics {
namespace {

using nexus::CommandResult;
using nexus::ErrorCode;

CommandResult invalid(std::string message)
{
    return CommandResult::failure(ErrorCode::InvalidArgument, std::move(message));
}

/* A prefix such as "debug log-to-udp" also matches "debug log-to-udpx". */
// TODO since this is used in multiple places, centralize in a shared location instead of duplicating code.
bool is_separated(std::string_view args)
{
    return args.empty() || args.front() == ' ' || args.front() == '\t';
}

// TODO since this is used in multiple places, centralize in a shared location instead of duplicating code.
CommandResult unknown()
{
    return CommandResult::failure(ErrorCode::UnknownCommand, "Unknown command, type help");
}

/* Removes and returns the first word. */
std::string_view next_word(std::string_view &args)
{
    args = nexus::cli::trim(args);
    const std::string_view word = args.substr(0, args.find_first_of(" \t"));
    args.remove_prefix(word.size());
    return word;
}

// TODO this should be pulled from a shared location in the storage component
const char *file_error(esp_err_t err)
{
    switch (err) {
    case ESP_ERR_INVALID_STATE: return "SD card is not mounted";
    case ESP_ERR_NOT_FOUND: return "No core dump is stored";
    case ESP_ERR_NOT_SUPPORTED: return "There is no coredump partition";
    default: return "Cannot write file";
    }
}

/* The path is everything after the command, spaces included. */
CommandResult save_coredump_command(nexus::InterfaceId, std::string_view args)
{
    if (!is_separated(args)) {
        return unknown();
    }
    const std::string_view path = nexus::cli::trim(args);
    if (path.empty()) {
        return invalid("Usage: debug save-coredump <filepath>");
    }
    const esp_err_t err = save_coredump(path);
    return err == ESP_OK ? CommandResult::success("OK saved\n") : invalid(file_error(err));
}

CommandResult log_to_disk_command(nexus::InterfaceId, std::string_view args)
{
    if (!is_separated(args)) {
        return unknown();
    }
    const std::string_view path = nexus::cli::trim(args);
    const esp_err_t err = set_disk_log(path);
    if (err != ESP_OK) {
        return invalid(file_error(err));
    }
    return CommandResult::success(path.empty() ? "OK disk logging off\n"
                                               : "OK disk logging on\n");
}

CommandResult log_to_udp_command(nexus::InterfaceId, std::string_view args)
{
    constexpr const char *kUsage = "Usage: debug log-to-udp [ip_or_hostname] [port]";
    if (!is_separated(args)) {
        return unknown();
    }
    const std::string_view host = next_word(args);
    const std::string_view port_text = next_word(args);
    if (!nexus::cli::trim(args).empty()) {
        return invalid(kUsage);
    }
    if (host.empty() || port_text.empty()) {
        return set_udp_log({}, 0) == ESP_OK ? CommandResult::success("OK UDP logging off\n")
                                             : invalid("Cannot stop UDP logging");
    }
    if (!cfg::parse_ipv4(host) && !cfg::is_hostname(host)) {
        return invalid("Not a host name or IPv4 address");
    }
    uint16_t port = 0;
    const auto [end, error] =
        std::from_chars(port_text.data(), port_text.data() + port_text.size(), port);
    if (error != std::errc() || end != port_text.data() + port_text.size() || port == 0) {
        return invalid("Port must be 1 to 65535");
    }
    return set_udp_log(host, port) == ESP_OK ? CommandResult::success("OK UDP logging on\n")
                                             : invalid("Cannot open a UDP socket");
}

}  // namespace

bool register_cli_commands(nexus::CommandRegistry &registry)
{
    bool ok = true;
    const auto add = [&](std::string prefix, nexus::CliCommandHandler handler,
                         std::string usage) {
        /* They change what the system does, or write the card. */
        ok &= registry.add_cli(std::move(prefix), std::move(handler), {std::move(usage)},
                               nexus::permission::kCliWrite) == nexus::CliRegisterError::None;
    };
    add("debug save-coredump", save_coredump_command, "debug save-coredump <filepath>");
    add("debug log-to-disk", log_to_disk_command, "debug log-to-disk [filepath]");
    add("debug log-to-udp", log_to_udp_command, "debug log-to-udp [ip_or_hostname] [port]");
    return ok;
}

}  // namespace diagnostics
