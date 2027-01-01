#include "config_cli.hpp"

#include <optional>
#include <string>
#include <vector>

#include "cli_output.hpp"
#include "config_store.hpp"
#include "console.hpp"
#include "esp_err.h"
#include "storage.hpp"

namespace console {
namespace {

using nexus::CommandResult;
using nexus::ErrorCode;

/* Larger than any export; stops a huge file filling memory. */
constexpr size_t kMaxConfigFileBytes = 64 * 1024;

CommandResult invalid(std::string message)
{
    return CommandResult::failure(ErrorCode::InvalidArgument, std::move(message));
}

CommandResult unknown()
{
    return CommandResult::failure(ErrorCode::UnknownCommand,
                                  "Unknown config command; type config help");
}

/* A prefix such as "config get" also matches "config getx". */
bool is_separated(std::string_view args)
{
    return args.empty() || args.front() == ' ' || args.front() == '\t';
}

/* The one setting name in args, or empty if there is not exactly one. */
std::string_view only_name(std::string_view args)
{
    args = nexus::cli::trim(args);
    return args.find_first_of(" \t") == std::string_view::npos ? args : std::string_view{};
}

CommandResult get_setting(nexus::InterfaceId, std::string_view args)
{
    if (!is_separated(args)) {
        return unknown();
    }
    const std::string_view name = only_name(args);
    if (name.empty()) {
        return invalid("Usage: config get <name>");
    }
    const auto value = cfg::store().get_text(name);
    if (!value) {
        return invalid(esp_err_to_name(value.error().code));
    }
    return CommandResult::success("OK " + *value + "\n");
}

CommandResult set_setting(nexus::InterfaceId, std::string_view args)
{
    if (!is_separated(args)) {
        return unknown();
    }
    if (!args.empty()) {
        // chop leading space
        args.remove_prefix(1);
    }
    // find first space (separator of setting name and value)
    const size_t space = args.find(' ');
    if (space == 0 || space == std::string_view::npos) {
        return invalid("Usage: config set <name> <value>");
    }
    /* Everything after the name is the value, spaces included. */
    const auto result = cfg::store().set_text(args.substr(0, space), args.substr(space + 1));
    return result ? CommandResult::success("OK\n") : invalid(result.error().message);
}

/* Only for settings with a text form, not stored data. */
CommandResult reset_setting(nexus::InterfaceId, std::string_view args)
{
    if (!is_separated(args)) {
        return unknown();
    }
    const std::string_view name = only_name(args);
    if (name.empty()) {
        return invalid("Usage: config reset <name>");
    }
    if (const auto value = cfg::store().get_text(name); !value) {
        return invalid(esp_err_to_name(value.error().code));
    }
    const auto result = cfg::store().reset(name);
    return result ? CommandResult::success("OK\n")
                  : invalid(esp_err_to_name(result.error().code));
}

CommandResult export_settings(nexus::InterfaceId, std::string_view args)
{
    if (!is_separated(args)) {
        return unknown();
    }
    args = nexus::cli::trim(args);
    std::optional<std::string_view> module;
    if (!args.empty()) {
        module = args;
    }
    const auto json = cfg::store().export_json(module);
    return json ? CommandResult::success(*json + "\n")
                : invalid("unknown module or out of memory");
}

CommandResult list_settings(nexus::InterfaceId, std::string_view args)
{
    if (!is_separated(args)) {
        return unknown();
    }
    args = nexus::cli::trim(args);
    std::optional<std::string_view> module;
    if (!args.empty()) {
        module = args;
    }
    const auto lines = cfg::store().list(module);
    if (lines.empty()) {
        return invalid("unknown module");
    }
    std::string text;
    for (const std::string &line : lines) {
        text += line + "\n";
    }
    return CommandResult::success(std::move(text));
}

const char *file_error(esp_err_t err)
{
    switch (err) {
    case ESP_ERR_INVALID_STATE: return "SD card is not mounted";
    case ESP_ERR_NOT_FOUND: return "File not found";
    case ESP_ERR_INVALID_ARG: return "Invalid path";
    case ESP_ERR_NO_MEM: return "Out of memory";
    case ESP_ERR_INVALID_SIZE: return "File is too large";
    default: return "Cannot access file";
    }
}

/* The path is everything after the command, spaces included. */
CommandResult save_config(nexus::InterfaceId, std::string_view args)
{
    if (!is_separated(args)) {
        return unknown();
    }
    const std::string_view path = nexus::cli::trim(args);
    if (path.empty()) {
        return invalid("Usage: config save <path>");
    }
    const auto json = cfg::store().export_json(std::nullopt);
    if (!json) {
        return invalid(json.error().message);
    }
    const esp_err_t err = storage::write_file(path, json->data(), json->size());
    return err == ESP_OK ? CommandResult::success("OK saved\n") : invalid(file_error(err));
}

CommandResult load_config(nexus::InterfaceId, std::string_view args)
{
    if (!is_separated(args)) {
        return unknown();
    }
    const std::string_view path = nexus::cli::trim(args);
    if (path.empty()) {
        return invalid("Usage: config load <path>");
    }
    std::vector<uint8_t> data;
    const esp_err_t err = storage::read_file(path, data, kMaxConfigFileBytes);
    if (err != ESP_OK) {
        return invalid(file_error(err));
    }
    const auto result = cfg::store().import_json(std::string(data.begin(), data.end()));
    return result ? CommandResult::success("OK loaded\n") : invalid(result.error().message);
}

}  // namespace

bool register_cli_commands(nexus::CommandRegistry &registry)
{
    bool ok = true;
    const auto add = [&](std::string prefix, nexus::CliCommandHandler handler,
                         std::string usage, std::optional<nexus::CommandId> permission) {
        ok &= registry.add_cli(std::move(prefix), std::move(handler), {std::move(usage)},
                               permission) ==
              nexus::CliRegisterError::None;
    };

    add("config", [&registry](nexus::InterfaceId, std::string_view args) {
        const std::string_view word = nexus::cli::trim(args);
        if (!is_separated(args) || (!word.empty() && word != "help")) {
            return unknown();
        }
        return CommandResult::success(registry.cli_help("config"));
    }, "config help", std::nullopt);
    using namespace nexus::permission;
    add("config get", get_setting, "config get <name>", kCliRead);
    add("config set", set_setting, "config set <name> <value>", kCliWrite);
    add("config reset", reset_setting, "config reset <name>", kCliWrite);
    add("config list", list_settings, "config list [module]", kCliRead);
    add("config export", export_settings, "config export [module]", kCliRead);
    add("config save", save_config, "config save <path>", kCliWrite);
    add("config load", load_config, "config load <path>", kCliWrite);
    /* Session handles these, as they change its state. */
    registry.add_cli_usage({"config import", "exit"});
    return ok;
}

std::string ConfigImport::import_json(const std::string &json)
{
    const auto result = cfg::store().import_json(json);
    return result ? "OK imported\n" : "ERR " + result.error().message + "\n";
}

}  // namespace console
