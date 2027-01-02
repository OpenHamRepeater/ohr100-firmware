#include "uart_settings.hpp"

#include <string_view>
#include <utility>

#include "config_store.hpp"
#include "esp_err.h"
#include "sdkconfig.h"

namespace console {
namespace {

const char *check_parity(std::string_view s)
{
    return s == "none" || s == "even" || s == "odd" ? nullptr : "must be none, even or odd";
}

const char *check_flow_control(std::string_view s)
{
    if (s == "rtscts") {
        /* Waiting on an unconnected CTS would stall the console and logging. */
        return CONFIG_UART_CONSOLE_RTS_PIN >= 0 && CONFIG_UART_CONSOLE_CTS_PIN >= 0
                   ? nullptr : "rtscts needs RTS and CTS pins, which this build does not set";
    }
    return s == "none" || s == "xonxoff" ? nullptr : "must be none, rtscts or xonxoff";
}

constexpr cfg::Item kItems[] = {
    {.key = "baud", .type = cfg::Type::Int,
     .def_int = CONFIG_ESP_CONSOLE_UART_BAUDRATE, .min = 1200, .max = 921600},
    /* 5 and 6 data bits cannot carry the console's text. */
    {.key = "data_bits", .type = cfg::Type::Int, .def_int = 8, .min = 7, .max = 8},
    {.key = "parity", .type = cfg::Type::Str,
     .def_str = "none", .min = 3, .max = 4, .check = check_parity},
    {.key = "stop_bits", .type = cfg::Type::Int, .def_int = 1, .min = 1, .max = 2},
    {.key = "flow_control", .type = cfg::Type::Str,
     .def_str = "none", .min = 4, .max = 7, .check = check_flow_control},
};

}  // namespace

void add_uart_module(std::function<void()> on_change)
{
    ESP_ERROR_CHECK(cfg::store().add_module(
        {.name = "uart", .items = kItems, .on_change = std::move(on_change)}));
}

}  // namespace console
