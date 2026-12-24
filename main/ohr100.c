#include <stdio.h>
#include <inttypes.h>

#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_system.h"
#include "esp_psram.h"
#include "esp_err.h"
#include "driver/gpio.h"
#include "web_ap.h"

/* GPIO0 monitoring task handle */
static TaskHandle_t gpio0_task_handle = NULL;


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


/*
 * GPIO0 Interrupt Service Routine
 *
 * Called automatically whenever GPIO0 changes state.
 * Notifies the GPIO monitoring task.
 */
static void gpio0_isr_handler(void *arg)
{
    BaseType_t higher_priority_task_woken = pdFALSE;

    vTaskNotifyGiveFromISR(
        gpio0_task_handle,
        &higher_priority_task_woken
    );

    if (higher_priority_task_woken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}


/*
 * GPIO0 Monitoring Task
 *
 * Sleeps until notified by the GPIO interrupt.
 * Reads and prints the current GPIO0 state.
 */
static void gpio0_monitor_task(void *arg)
{
    (void)arg;

    while (1) {

        // Block until GPIO0 generates an interrupt.
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        // Read the current GPIO0 state.
        int level = gpio_get_level(GPIO_NUM_0);

        // Print binary state to serial console.
        printf("GPIO0 state: %d\n", level);
    }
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

    /* Start Wi-Fi and web server */
    ESP_ERROR_CHECK(web_ap_start());


    /*
     * GPIO0 INTERRUPT MONITORING
     */

    printf("\n--- GPIO0 Interrupt Monitoring ---\n");

    /* Configure GPIO0 as an input with interrupts on both edges. */
    gpio_config_t gpio0_config = {
        .pin_bit_mask = (1ULL << GPIO_NUM_0),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE
    };

    ESP_ERROR_CHECK(gpio_config(&gpio0_config));

    /* Create GPIO0 monitoring task. */
    if (xTaskCreate(
            gpio0_monitor_task,
            "gpio0_monitor",
            3072,
            NULL,
            5,
            &gpio0_task_handle
        ) != pdPASS) {

        printf("ERROR: Failed to create GPIO0 monitor task\n");
        return;
    }

    /* Install GPIO interrupt service. */
    esp_err_t isr_err = gpio_install_isr_service(0);

    if (isr_err != ESP_OK && isr_err != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(isr_err);
    }

    /* Attach interrupt handler to GPIO0. */
    ESP_ERROR_CHECK(
        gpio_isr_handler_add(
            GPIO_NUM_0,
            gpio0_isr_handler,
            NULL
        )
    );

    printf("GPIO0 interrupt monitoring started\n");
    printf("Waiting for GPIO0 state changes...\n");
}
