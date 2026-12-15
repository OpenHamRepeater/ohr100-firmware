// SPDX-License-Identifier: AGPL-3.0-or-later
#include "esp_log.h"

#include "platform.h"
#include "repeater_core.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "OHR100 repeater controller starting");
    platform_init();
    repeater_core_init();
}
