#include <cstdio>

#include "config_cli.hpp"
#include "console.hpp"
#include "console_modes.hpp"
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

namespace console {
namespace {

constexpr auto kUart = static_cast<uart_port_t>(CONFIG_ESP_CONSOLE_UART_NUM);

bool g_cli[nexus::kLastTelnetInterface + 1];

void uart_task(void *argument)
{
    auto &nexus = *static_cast<nexus::Nexus *>(argument);
    static ConfigImport backend;
    static Session session(nexus, cli_flag(nexus.id()), backend, [](std::string_view text) {
        fwrite(text.data(), 1, text.size(), stdout);
        fflush(stdout);
    }, true);

    while (true) {
        char c;
        if (uart_read_bytes(kUart, &c, 1, portMAX_DELAY) == 1) {
            session.feed({&c, 1});
        }
    }
}

}  // namespace

bool &cli_flag(nexus::InterfaceId id)
{
    return g_cli[id];
}

bool enter_cli(nexus::InterfaceId id)
{
    if (!nexus::is_text_interface(id)) {
        return false;
    }
    g_cli[id] = true;
    return true;
}

esp_err_t start_uart(nexus::Nexus &nexus)
{
    /* The large receive buffer absorbs pasted JSON. */
    const esp_err_t err = uart_driver_install(kUart, kMaxJson, 0, 0, nullptr, 0);
    if (err != ESP_OK) {
        return err;
    }
    uart_vfs_dev_use_driver(kUart);
    if (xTaskCreate(uart_task, "uart_console", 8192, &nexus, 4, nullptr) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

}  // namespace console
