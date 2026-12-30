#include "config_cli.hpp"

#include <optional>

#include "config_store.hpp"
#include "console.hpp"
#include "esp_err.h"

namespace console {
namespace {

// TODO add command to list out all IDs and their module.name description

/* Split off the first word. rest is left empty (no value) if there was no
 * space, which differs from a space followed by nothing. */
std::string_view next_word(std::optional<std::string_view> &rest)
{
    const std::string_view text = rest.value_or("");
    const size_t space = text.find(' ');
    if (space == std::string_view::npos) {
        rest.reset();
    } else {
        rest = text.substr(space + 1);
    }
    return text.substr(0, space);
}

std::string error(const char *why)
{
    return std::string("ERR ") + why + "\n";
}

/* get, set and reset. */
std::string value_command(std::string_view command, std::optional<std::string_view> rest)
{
    const std::string_view name = next_word(rest);

    cfg::Store &config = cfg::store();
    if (command == "get") {
        const auto value = config.get_text(name);
        return value ? "OK " + *value + "\n" : error(esp_err_to_name(value.error().code));
    }
    if (command == "set") {
        if (!rest) {
            return error("usage: set <name> <value>");
        }
        /* Everything after the name is the value, spaces included. */
        const auto result = config.set_text(name, *rest);
        return result ? "OK\n" : error(result.error().message.c_str());
    }
    /* reset. Only for settings with a text form, not stored data. */
    if (const auto value = config.get_text(name); !value) {
        return error(esp_err_to_name(value.error().code));
    }
    const auto result = config.reset(name);
    return result ? "OK\n" : error(esp_err_to_name(result.error().code));
}

}  // namespace

/* Kept here with run(), which handles these without registered prefixes. */
void add_cli_usage(nexus::CommandRegistry &registry)
{
    registry.add_cli_usage({"exit", "export [module]", "get <name>", "import",
                            "reset <name>", "set <name> <value>"});
}

std::string ConfigCli::run(std::string_view line)
{
    std::optional<std::string_view> rest = line;
    const std::string_view command = next_word(rest);

    if (command == "export") {
        const auto json = cfg::store().export_json(rest);
        return json ? *json + "\n" : error("unknown module or out of memory");
    }
    if ((command == "get" || command == "set" || command == "reset") && rest) {
        return value_command(command, rest);
    }
    return "Commands: get <name> | set <name> <value> | reset <name> |\n"
           "  export [module] | import | exit\n";
}

std::string ConfigCli::import_json(const std::string &json)
{
    const auto result = cfg::store().import_json(json);
    return result ? "OK imported\n" : error(result.error().message.c_str());
}

}  // namespace console
