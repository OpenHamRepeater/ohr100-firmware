#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_err.h"

inline constexpr int ESP_PARTITION_TYPE_DATA = 1;
inline constexpr int ESP_PARTITION_SUBTYPE_DATA_COREDUMP = 3;

struct esp_partition_t {
    size_t size;
};

const esp_partition_t *esp_partition_find_first(int type, int subtype, const char *label);
esp_err_t esp_partition_read(const esp_partition_t *partition, size_t offset, void *out,
                             size_t size);
