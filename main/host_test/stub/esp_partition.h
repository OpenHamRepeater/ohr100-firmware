#pragma once

#include <cstdint>

inline constexpr int ESP_PARTITION_TYPE_APP = 0;

enum esp_partition_subtype_t {
    ESP_PARTITION_SUBTYPE_APP_FACTORY = 0,
    ESP_PARTITION_SUBTYPE_APP_OTA_0 = 16,
    ESP_PARTITION_SUBTYPE_APP_OTA_1 = 17,
};

struct esp_partition_t {
    esp_partition_subtype_t subtype;
};

const esp_partition_t *esp_partition_find_first(int type,
                                                esp_partition_subtype_t subtype,
                                                const char *label);
