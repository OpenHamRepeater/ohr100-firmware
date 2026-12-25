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
#include "nvs_flash.h"
#include "config_store.hpp"
#include "sd_card.hpp"
#include "sd_log.hpp"
#include "serial_config.hpp"
#include "storage_settings.hpp"
#include "web_server.hpp"
#include "wifi_ap.hpp"

/* GPIO0 monitoring task handle */
static TaskHandle_t gpio0_task_handle = NULL;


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


extern "C" void app_main(void)
{
    printf("Hello world!\n");

    /* NVS holds the configuration and Wi-Fi calibration data. */
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_err);
    ESP_ERROR_CHECK(cfg::store().init());

    ESP_ERROR_CHECK(sd::init());
    ESP_ERROR_CHECK(sd::log_start());
    ESP_ERROR_CHECK(storage::start());
    sd::log("Boot, reset reason %d", (int)esp_reset_reason());

    /* Each feature registers its own settings as it starts. */
    ESP_ERROR_CHECK(wifi::start_ap());
    ESP_ERROR_CHECK(web::start());
    ESP_ERROR_CHECK(serial::start());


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
            2048,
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
}
