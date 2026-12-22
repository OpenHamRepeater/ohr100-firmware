#include <stdio.h>
#include <inttypes.h>

#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_system.h"
#include "esp_psram.h"

static void print_psram_info(void)
{
#if defined(CONFIG_SPIRAM) && CONFIG_SPIRAM

    printf("\n--- PSRAM Information ---\n");

    // PSRAM is initialized automatically by ESP-IDF during startup.
    // Do not call esp_psram_init() again here.
    if (!esp_psram_is_initialized()) {
        printf("PSRAM: NOT DETECTED (initialization failed)\n");
        return;
    }

    size_t psram_size = esp_psram_get_size();

    if (psram_size == 0) {
        printf("PSRAM: NOT DETECTED (size unavailable)\n");
        return;
    }

    printf("PSRAM: DETECTED\n");

    // Print detected PSRAM size
    printf("PSRAM size: %zu bytes (%zu.%02zu MiB)\n",
           psram_size,
           psram_size / (1024 * 1024),
           ((psram_size % (1024 * 1024)) * 100) / (1024 * 1024));

    // Print configured PSRAM bus mode
#if defined(CONFIG_SPIRAM_MODE_OCT) && CONFIG_SPIRAM_MODE_OCT
    printf("PSRAM mode: Octal (8-bit, DTR)\n");
#else
    printf("PSRAM mode: Quad (4-bit, STR)\n");
#endif

    // Print configured PSRAM clock speed
#ifdef CONFIG_SPIRAM_SPEED
    printf("PSRAM clock: %d MHz\n", CONFIG_SPIRAM_SPEED);

#if defined(CONFIG_SPIRAM_MODE_OCT) && CONFIG_SPIRAM_MODE_OCT
    printf("PSRAM data rate: %d MT/s per data line (DTR)\n",
           CONFIG_SPIRAM_SPEED * 2);
#else
    printf("PSRAM data rate: %d MT/s per data line (STR)\n",
           CONFIG_SPIRAM_SPEED);
#endif

#else
    printf("PSRAM clock: Unknown\n");
#endif

#else

    printf("\n--- PSRAM Information ---\n");
    printf("PSRAM: DISABLED in sdkconfig (CONFIG_SPIRAM not set)\n");

#endif

    printf("-------------------------\n\n");
}

void app_main(void)
{
    printf("Hello world!\n");

    /* Print chip information */
    esp_chip_info_t chip_info;
    uint32_t flash_size;

    esp_chip_info(&chip_info);

    printf("This is %s chip with %d CPU core(s), %s%s%s%s%s%s, ",
           CONFIG_IDF_TARGET,
           chip_info.cores,
           (chip_info.features & CHIP_FEATURE_WIFI_BGN) ? "WiFi" : "",
           ((chip_info.features & CHIP_FEATURE_WIFI_BGN) &&
            (chip_info.features & (CHIP_FEATURE_BT | CHIP_FEATURE_BLE))) ? "/" : "",
           (chip_info.features & CHIP_FEATURE_BT) ? "BT" : "",
           ((chip_info.features & CHIP_FEATURE_BT) &&
            (chip_info.features & CHIP_FEATURE_BLE)) ? "/" : "",
           (chip_info.features & CHIP_FEATURE_BLE) ? "BLE" : "",
           (chip_info.features & CHIP_FEATURE_IEEE802154) ?
                ", 802.15.4 (Zigbee/Thread)" : "");

    unsigned major_rev = chip_info.revision / 100;
    unsigned minor_rev = chip_info.revision % 100;

    printf("silicon revision v%d.%d, ", major_rev, minor_rev);

    if (esp_flash_get_size(NULL, &flash_size) != ESP_OK) {
        printf("Get flash size failed\n");
        return;
    }

    printf("%" PRIu32 "MB %s flash\n",
           flash_size / (uint32_t)(1024 * 1024),
           (chip_info.features & CHIP_FEATURE_EMB_FLASH) ?
                "embedded" : "external");

    /* Print PSRAM information */
    print_psram_info();

    printf("Minimum free heap size: %" PRIu32 " bytes\n",
           esp_get_minimum_free_heap_size());

    for (int i = 10; i >= 0; i--) {
        printf("Restarting in %d seconds...\n", i);
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }

    printf("Restarting now.\n");
    fflush(stdout);
    esp_restart();
}
