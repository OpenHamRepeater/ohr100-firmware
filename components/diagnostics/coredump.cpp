#include "coredump.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "esp_partition.h"
#include "storage.hpp"

namespace diagnostics {
namespace {

constexpr size_t kChunk = 4096;

}  // namespace

esp_err_t save_coredump(std::string_view path)
{
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
    if (!partition) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    /* A core dump starts with its length, so erased flash means there is none.
     * Check before opening the file, to leave an existing one alone. */
    uint32_t length = 0;
    esp_err_t err = esp_partition_read(partition, 0, &length, sizeof(length));
    if (err != ESP_OK) {
        return err;
    }
    if (length == UINT32_MAX) {
        return ESP_ERR_NOT_FOUND;
    }
    if (!storage::available()) {
        return ESP_ERR_INVALID_STATE;
    }

    FILE *file = storage::open_file(path, "wb");
    if (!file) {
        return ESP_FAIL;
    }
    std::vector<uint8_t> buffer(kChunk);
    for (size_t offset = 0; offset < partition->size && err == ESP_OK; offset += kChunk) {
        const size_t size = std::min<size_t>(kChunk, partition->size - offset);
        err = esp_partition_read(partition, offset, buffer.data(), size);
        if (err == ESP_OK && std::fwrite(buffer.data(), 1, size, file) != size) {
            err = ESP_FAIL;
        }
    }
    const esp_err_t close_err = storage::close_file(file);
    return err != ESP_OK ? err : close_err;
}

}  // namespace diagnostics
