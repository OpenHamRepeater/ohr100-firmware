#include <stdio.h>
#include <inttypes.h>

#include "auth_device.hpp"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_system.h"
#include "esp_psram.h"
#include "esp_err.h"
#include "nvs_flash.h"
#include "config_store.hpp"
#include "serial_config.hpp"
#include "web_server.hpp"
#include "network.hpp"

extern "C" void app_main(void)
{
    // TODO get the build to inject the version into this string
    // TODO use ESP_LOGI()
    printf("Starting OpenHamRouter Firmware vFIRMWARE_VERSION_STR\n");

    /* NVS holds the configuration and Wi-Fi calibration data. */
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_err);

    /* Each feature registers its own settings as it starts. */
    auth::start();      /* first: it adds settings before other tasks start */
    ESP_ERROR_CHECK(net::start());
    ESP_ERROR_CHECK(web::start());
    ESP_ERROR_CHECK(serial::start());

    // TODO use ESP_LOGI()
    printf("All tasks started\n");
}
