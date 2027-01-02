#include <atomic>
#include <cstdio>
#include <string>

#include "config_cli.hpp"
#include "config_store.hpp"
#include "console.hpp"
#include "console_modes.hpp"
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "uart_settings.hpp"

namespace console {
namespace {

constexpr auto kUart = static_cast<uart_port_t>(CONFIG_ESP_CONSOLE_UART_NUM);

bool g_cli[nexus::kLastTelnetInterface + 1];
/* Set by any task that changes a setting; only the UART task acts on it. */
std::atomic<bool> g_settings_changed;

/* RX FIFO levels, in bytes, for flow control. */
constexpr int kRxFifoResume = 32;
constexpr int kRxFifoStop = 96;

void apply_settings()
{
    const auto &store = cfg::store();
    const int baud = store.get<int32_t>("uart.baud").value();
    const int data_bits = store.get<int32_t>("uart.data_bits").value();
    const std::string parity = store.get<std::string>("uart.parity").value();
    const int stop_bits = store.get<int32_t>("uart.stop_bits").value();
    const std::string flow = store.get<std::string>("uart.flow_control").value();

    /* Let replies already written leave at the old settings. Not for ever, as
     * flow control may be holding them back. */
    uart_wait_tx_done(kUart, pdMS_TO_TICKS(1000));

    ESP_ERROR_CHECK_WITHOUT_ABORT(uart_set_baudrate(kUart, baud));
    ESP_ERROR_CHECK_WITHOUT_ABORT(
        uart_set_word_length(kUart, data_bits == 7 ? UART_DATA_7_BITS : UART_DATA_8_BITS));
    ESP_ERROR_CHECK_WITHOUT_ABORT(uart_set_parity(
        kUart, parity == "even"  ? UART_PARITY_EVEN
               : parity == "odd" ? UART_PARITY_ODD
                                 : UART_PARITY_DISABLE));
    ESP_ERROR_CHECK_WITHOUT_ABORT(
        uart_set_stop_bits(kUart, stop_bits == 2 ? UART_STOP_BITS_2 : UART_STOP_BITS_1));

    const bool hardware = flow == "rtscts";
    if (hardware) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(uart_set_pin(kUart, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE,
                                                   CONFIG_UART_CONSOLE_RTS_PIN,
                                                   CONFIG_UART_CONSOLE_CTS_PIN));
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(uart_set_hw_flow_ctrl(
        kUart, hardware ? UART_HW_FLOWCTRL_CTS_RTS : UART_HW_FLOWCTRL_DISABLE, kRxFifoStop));
    ESP_ERROR_CHECK_WITHOUT_ABORT(
        uart_set_sw_flow_ctrl(kUart, flow == "xonxoff", kRxFifoResume, kRxFifoStop));

    uint32_t actual = 0;
    uart_get_baudrate(kUart, &actual);
    ESP_LOGI("uart", "Console: %u baud, %d%c%d, flow control %s", static_cast<unsigned>(actual),
             data_bits, parity == "even" ? 'E' : parity == "odd" ? 'O' : 'N', stop_bits,
             flow.c_str());
}

void uart_task(void *argument)
{
    auto &nexus = *static_cast<nexus::Nexus *>(argument);
    static ConfigImport backend;
    static Session session(nexus, cli_flag(nexus.id()), backend, [](std::string_view text) {
        fwrite(text.data(), 1, text.size(), stdout);
        fflush(stdout);
    }, true);

    session.start();
    while (true) {
        /* Between reads, so the reply to "config set uart..." has been written. */
        if (g_settings_changed.exchange(false)) {
            apply_settings();
        }
        char c;
        // wait up to 1 second to get input, allows polling for session state while waiting on input
        if (uart_read_bytes(kUart, &c, 1, pdMS_TO_TICKS(1000)) == 1) {
            session.feed({&c, 1});
        } else {
            session.poll();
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

void add_uart_settings()
{
    add_uart_module([] { g_settings_changed = true; });
}

esp_err_t start_uart(nexus::Nexus &nexus)
{
    /* The large receive buffer absorbs pasted JSON. */
    const esp_err_t err = uart_driver_install(kUart, kMaxJson, 0, 0, nullptr, 0);
    if (err != ESP_OK) {
        return err;
    }
    uart_vfs_dev_use_driver(kUart);
    g_settings_changed = false;
    apply_settings();
    if (xTaskCreate(uart_task, "uart_console", 8192, &nexus, 4, nullptr) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

}  // namespace console
