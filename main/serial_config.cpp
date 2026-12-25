#include "serial_config.hpp"

#include <charconv>
#include <cstdio>
#include <optional>
#include <string>

#include "config_store.hpp"
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sd_console.hpp"
#include "sdkconfig.h"

namespace serial {
namespace {

// TODO add command to list out all IDs and their module.name description

constexpr auto kUart = static_cast<uart_port_t>(CONFIG_ESP_CONSOLE_UART_NUM);
constexpr size_t kMaxLine = 511;
constexpr size_t kMaxJson = 8192;

/* Read one line, echoing it. Returns false if it was too long. */
bool read_line(std::string &line)
{
    static char previous;
    bool fits = true;
    line.clear();
    while (true) {
        char c;
        if (uart_read_bytes(kUart, &c, 1, portMAX_DELAY) != 1) {
            continue;
        }
        const bool second_of_crlf = (c == '\n' && previous == '\r');
        previous = c;
        if (second_of_crlf) {
            continue;
        }
        if (c == '\r' || c == '\n') {
            printf("\n");
            return fits;
        }
        if (c == '\b' || c == 0x7f) {
            if (!line.empty()) {
                line.pop_back();
                printf("\b \b");
            }
        } else if (line.size() < kMaxLine) {
            line += c;
            putchar(c);
        } else {
            fits = false;
        }
        fflush(stdout);
    }
}

/* Collect JSON lines up to a line saying END (or CANCEL), then import. */
void import_json()
{
    std::string json, line;
    json.reserve(kMaxJson);
    line.reserve(kMaxLine);
    bool fits = true;
    printf("Paste JSON, then END (or CANCEL)\n");
    while (true) {
        const bool line_fits = read_line(line);
        if (line == "END" || line == "CANCEL") {
            break;
        }
        if (!line_fits || json.size() + line.size() + 2 > kMaxJson) {
            fits = false;   /* keep reading so the rest is not run as commands */
            continue;
        }
        json += line;
        json += '\n';
    }

    if (line == "CANCEL") {
        printf("Cancelled\n");
    } else if (!fits) {
        printf("ERR input too long\n");
    } else if (const auto result = cfg::store().import_json(json)) {
        printf("OK imported\n");
    } else {
        printf("ERR %s\n", result.error().message.c_str());
    }
}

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

/* get, set and reset. */
void id_command(std::string_view command, std::optional<std::string_view> rest)
{
    const std::string_view id_text = next_word(rest);
    const char *last = id_text.data() + id_text.size();
    cfg::CfgId id = 0;
    const auto [end, error] = std::from_chars(id_text.data(), last, id);
    if (error != std::errc{} || end != last || id == 0) {
        printf("ERR bad ID\n");
        return;
    }

    cfg::Store &config = cfg::store();
    if (command == "get") {
        if (const auto value = config.get_text(id, false)) {
            printf("OK %s\n", value->c_str());
        } else {
            printf("ERR %s\n", esp_err_to_name(value.error().code));
        }
    } else if (command == "set") {
        if (!rest) {
            printf("ERR usage: set <id> <value>\n");
        /* Everything after the ID is the value, spaces included. */
        } else if (const auto result = config.set_text(id, false, *rest)) {
            printf("OK\n");
        } else {
            printf("ERR %s\n", result.error().message.c_str());
        }
    } else {
        const auto result = config.reset(id);
        printf("%s\n", result ? "OK" : esp_err_to_name(result.error().code));
    }
}

void run_command(std::string_view line)
{
    std::optional<std::string_view> rest = line;
    const std::string_view command = next_word(rest);

    if (command == "export" || command == "export-secrets") {
        const auto json = cfg::store().export_json(rest, command == "export-secrets");
        printf("%s\n", json ? json->c_str() : "ERR unknown module or out of memory");
    } else if (command == "import") {
        import_json();
    } else if (command == "sd") {
        sd_console::run(rest.value_or(""));
    } else if ((command == "get" || command == "set" || command == "reset") && rest) {
        id_command(command, rest);
    } else if (!command.empty()) {
        printf("Commands: get <id> | set <id> <value> | reset <id> |\n"
               "  export [module] | export-secrets [module] | import | sd\n");
    }
}

void serial_task(void *)
{
    std::string line;
    line.reserve(kMaxLine);
    while (true) {
        if (read_line(line)) {
            run_command(line);
        } else {
            printf("ERR line too long\n");
        }
    }
}

}  // namespace

esp_err_t start()
{
    /* The large receive buffer absorbs pasted JSON. */
    const esp_err_t err = uart_driver_install(kUart, kMaxJson, 0, 0, nullptr, 0);
    if (err != ESP_OK) {
        return err;
    }
    uart_vfs_dev_use_driver(kUart);
    if (xTaskCreate(serial_task, "serial_cfg", 8192, nullptr, 4, nullptr) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

}  // namespace serial
