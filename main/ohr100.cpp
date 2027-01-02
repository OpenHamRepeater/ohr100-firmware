#include <stdio.h>
#include <inttypes.h>

#include "auth_commands.hpp"
#include "auth_device.hpp"
#include "builtin_commands.hpp"
#include "config_cli.hpp"
#include "config_store.hpp"
#include "console.hpp"
#include "diagnostics.hpp"
#include "esp_chip_info.h"
#include "esp_app_desc.h"
#include "esp_err.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "freertos_lock.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "network.hpp"
#include "nexus.hpp"
#include "nvs_flash.h"
#include "sdkconfig.h"
#include "storage.hpp"
#include "system_cli.hpp"
#include "timekeeping.hpp"
#include "web_server.hpp"

static constexpr const char *kTag = "ohr100";

#if CONFIG_OHR_TEST_COMMANDS
/* "999 NNN" keeps the execution lock for NNN tenths of a second. */
static bool register_test_commands(nexus::CommandRegistry &registry)
{
    return registry.add({999, "test: hold the lock",
                         [](nexus::InterfaceId id, std::string_view args) {
                             const auto tenths = nexus::parse_digits(args, 3);
                             if (!tenths) {
                                 return nexus::CommandResult::failure(
                                     nexus::ErrorCode::InvalidArgument, "Expected 3 digits");
                             }
                             printf("TEST lock held by %u\n", id);
                             vTaskDelay(pdMS_TO_TICKS(*tenths * 100));
                             return nexus::CommandResult::success("held");
                         }}) == nexus::RegisterError::None;
}
#endif

extern "C" void app_main(void)
{
    ESP_LOGI(kTag, "Starting OpenHamRouter Firmware v%s", esp_app_get_description()->version);

    /* NVS holds the configuration. Wi-Fi calibration data uses the phy_init
     * partition (CONFIG_ESP_PHY_CALIBRATION_MODE). */
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_err);

    /* Each feature registers its own settings as it starts. */
    auth::Auth &users = auth::start();  /* first: it adds settings before other tasks start */

    console::add_telnet_settings();
    console::add_uart_settings();

    /* All commands are registered before any interface takes them. */
    static nexus::CommandRegistry registry;
    static nexus::FreeRtosLock lock;
    bool registered = true;

    /* COMMAND MODE */
    registered &=auth::register_commands(registry, users);
    registered &= nexus::register_builtin_commands(registry, console::enter_cli);
#if CONFIG_OHR_TEST_COMMANDS
    registered &= register_test_commands(registry);
#endif

    /* CLI MODE */
    registered &= console::register_cli_commands(registry);
    registered &= net::register_cli_commands(registry);
    registered &= system_cli::register_cli_commands(registry);
    registered &= timekeeping::register_cli_commands(registry);
    registered &= storage::register_cli_commands(registry);
    registered &= diagnostics::register_cli_commands(registry);

    ESP_ERROR_CHECK(registered ? ESP_OK : ESP_FAIL);
    static nexus::Nexus uart(nexus::kUartInterface, registry, lock, users);

    ESP_ERROR_CHECK(storage::start());
    ESP_ERROR_CHECK(diagnostics::start());
    ESP_ERROR_CHECK(net::start());
    ESP_ERROR_CHECK(timekeeping::start());
    ESP_ERROR_CHECK(web::start(users, lock));
    ESP_ERROR_CHECK(console::start_uart(uart));
    ESP_ERROR_CHECK(console::start_telnet(registry, lock, users, [&users](nexus::InterfaceId id) {
        users.end_session(id);
    }));

    ESP_LOGI(kTag, "All tasks started");
}
