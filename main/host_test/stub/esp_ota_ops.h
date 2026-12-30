#pragma once

#include "esp_app_desc.h"
#include "esp_err.h"
#include "esp_partition.h"

const esp_partition_t *esp_ota_get_running_partition();
esp_err_t esp_ota_get_partition_description(const esp_partition_t *partition,
                                             esp_app_desc_t *description);
