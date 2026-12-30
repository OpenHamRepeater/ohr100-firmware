#include "storage.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <sys/stat.h>
#include <dirent.h>

#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "ff.h"
#include "nvs.h"
#include "sdkconfig.h"
#include "sdmmc_cmd.h"

namespace storage {
namespace {

constexpr char kTag[] = "storage";
constexpr size_t kAllocationUnit = 16 * 1024;
std::mutex g_mutex;
sdmmc_card_t *g_card = nullptr;
bool g_mounted = false;

bool configured()
{
    return CONFIG_OHR_SD_PIN_MOSI >= 0 && CONFIG_OHR_SD_PIN_MISO >= 0 &&
           CONFIG_OHR_SD_PIN_SCLK >= 0 && CONFIG_OHR_SD_PIN_CS >= 0;
}

bool valid_relative_path(std::string_view path)
{
    if (path.empty()) return true;
    if (path.front() == '/' || path.find('\\') != std::string_view::npos ||
        path.find('\0') != std::string_view::npos) return false;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = path.find('/', start);
        const std::string_view part = path.substr(
            start, end == std::string_view::npos ? path.size() - start : end - start);
        if (part == "." || part == "..") return false;
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return true;
}

std::string full_path(std::string_view path)
{
    std::string result(kMountPoint);
    if (!path.empty()) {
        result += '/';
        result.append(path);
    }
    return result;
}

}  // namespace

esp_err_t start()
{
    std::scoped_lock lock(g_mutex);
    if (g_mounted) return ESP_OK;
    if (!configured()) {
        ESP_LOGW(kTag, "SD card pins are not configured; SD storage disabled");
        return ESP_OK;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = CONFIG_OHR_SD_SPI_HOST;

    spi_bus_config_t bus = {};
    bus.mosi_io_num = CONFIG_OHR_SD_PIN_MOSI;
    bus.miso_io_num = CONFIG_OHR_SD_PIN_MISO;
    bus.sclk_io_num = CONFIG_OHR_SD_PIN_SCLK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = CONFIG_OHR_SD_MAX_TRANSFER;
    esp_err_t err = spi_bus_initialize(static_cast<spi_host_device_t>(host.slot),
                                       &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(kTag, "SD SPI bus unavailable: %s", esp_err_to_name(err));
        return ESP_OK; // The SD card is optional; leave the rest of the device running.
    }

    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = static_cast<spi_host_device_t>(host.slot);
    slot.gpio_cs = static_cast<gpio_num_t>(CONFIG_OHR_SD_PIN_CS);

    const esp_vfs_fat_sdmmc_mount_config_t mount = {
        .format_if_mount_failed = false,
        .max_files = 8, // TODO change this to a CONFIG or at least a global const
        .allocation_unit_size = kAllocationUnit,
        .disk_status_check_enable = false,
        .use_one_fat = false,
    };
    err = esp_vfs_fat_sdspi_mount(kMountPoint, &host, &slot, &mount, &g_card);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "SD card not mounted: %s", esp_err_to_name(err));
        g_card = nullptr;
        return ESP_OK;
    }
    g_mounted = true;
    ESP_LOGI(kTag, "SD card mounted at %s", kMountPoint);
    return ESP_OK;
}

bool available()
{
    std::scoped_lock lock(g_mutex);
    return g_mounted;
}

Space sd_space()
{
    std::scoped_lock lock(g_mutex);
    Space result{};
    result.mounted = g_mounted;
    if (!g_mounted) return result;
    FATFS *fs = nullptr;
    DWORD free_clusters = 0;
    if (f_getfree("0:", &free_clusters, &fs) == FR_OK && fs) {
        result.total_bytes = static_cast<uint64_t>(fs->n_fatent - 2) * fs->csize * 512;
        result.free_bytes = static_cast<uint64_t>(free_clusters) * fs->csize * 512;
    }
    return result;
}

esp_err_t list(std::string_view path, std::vector<Entry> &entries)
{
    if (!valid_relative_path(path)) return ESP_ERR_INVALID_ARG;
    if (!available()) return ESP_ERR_INVALID_STATE;
    const std::string directory = full_path(path);
    DIR *dir = opendir(directory.c_str());
    if (!dir) return errno == ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    entries.clear();
    while (dirent *item = readdir(dir)) {
        if (!std::strcmp(item->d_name, ".") || !std::strcmp(item->d_name, "..")) continue;
        Entry entry;
        entry.name = item->d_name;
        const std::string child = directory + "/" + entry.name;
        struct stat info {};
        if (stat(child.c_str(), &info) == 0) {
            entry.directory = S_ISDIR(info.st_mode);
            entry.size_bytes = entry.directory ? 0 : static_cast<uint64_t>(info.st_size);
        }
        entries.push_back(std::move(entry));
    }
    closedir(dir);
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        if (a.directory != b.directory) return a.directory > b.directory;
        return a.name < b.name;
    });
    return ESP_OK;
}

FILE *open_file(std::string_view path, const char *mode)
{
    if (!mode || !valid_relative_path(path) || path.empty() || !available()) {
        errno = EINVAL;
        return nullptr;
    }
    /* Do not allow update modes with implicit truncation surprises; stdio
     * modes remain available for stream use, including r+b and w+b. */
    for (const char *p = mode; *p; ++p) {
        if (*p != 'r' && *p != 'w' && *p != 'a' && *p != 'b' &&
            *p != '+' && *p != 'x') {
            errno = EINVAL;
            return nullptr;
        }
    }
    const std::string filename = full_path(path);
    return std::fopen(filename.c_str(), mode);
}

// TODO allow passing in a max size. Will throw an error if file is larger than the max; 0 is unlimited
esp_err_t read_file(std::string_view path, std::vector<uint8_t> &data)
{
    FILE *file = open_file(path, "rb");
    if (!file) return errno == ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    data.clear();
    uint8_t buffer[4096];
    while (true) {
        const size_t count = std::fread(buffer, 1, sizeof(buffer), file);
        data.insert(data.end(), buffer, buffer + count);
        // reached the end or error
        if (count < sizeof(buffer)) {
            const bool failed = std::ferror(file);
            std::fclose(file);
            return failed ? ESP_FAIL : ESP_OK;
        }
    }
}

esp_err_t write_file(std::string_view path, const void *data, size_t size)
{
    if (size && !data) return ESP_ERR_INVALID_ARG;
    FILE *file = open_file(path, "wb");
    if (!file) return ESP_FAIL;
    const size_t written = std::fwrite(data, 1, size, file);
    const int flush_error = std::fflush(file);
    const int close_error = std::fclose(file);
    return written == size && flush_error == 0 && close_error == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t append_file(std::string_view path, const void *data, size_t size)
{
    if (size && !data) return ESP_ERR_INVALID_ARG;
    FILE *file = open_file(path, "ab");
    if (!file) return ESP_FAIL;
    const size_t written = std::fwrite(data, 1, size, file);
    const int flush_error = std::fflush(file);
    const int close_error = std::fclose(file);
    return written == size && flush_error == 0 && close_error == 0 ? ESP_OK : ESP_FAIL;
}

}  // namespace storage
