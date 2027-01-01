#include "storage.hpp"

#include <algorithm>
#include <array>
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
#include "driver/spi_master.h"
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
constexpr size_t kMaxOpenFiles = 8;
std::mutex g_mutex;
sdmmc_card_t *g_card = nullptr;
bool g_mounted = false;
bool g_bus_initialized = false;
std::array<FILE *, kMaxOpenFiles> g_open_files{};

bool configured()
{
    return CONFIG_OHR_SD_PIN_MOSI >= 0 && CONFIG_OHR_SD_PIN_MISO >= 0 &&
           CONFIG_OHR_SD_PIN_SCLK >= 0 && CONFIG_OHR_SD_PIN_CS >= 0;
}

bool has_open_files_locked()
{
    return std::any_of(g_open_files.begin(), g_open_files.end(),
                       [](FILE *file) { return file != nullptr; });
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

spi_host_device_t sd_spi_host()
{
    return static_cast<spi_host_device_t>(CONFIG_OHR_SD_SPI_HOST);
}

esp_err_t initialize_bus_locked()
{
    if (g_bus_initialized) return ESP_OK;

    spi_bus_config_t bus = {};
    bus.mosi_io_num = CONFIG_OHR_SD_PIN_MOSI;
    bus.miso_io_num = CONFIG_OHR_SD_PIN_MISO;
    bus.sclk_io_num = CONFIG_OHR_SD_PIN_SCLK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = CONFIG_OHR_SD_MAX_TRANSFER;

    const esp_err_t err = spi_bus_initialize(sd_spi_host(), &bus, SPI_DMA_CH_AUTO);
    if (err == ESP_OK) {
        g_bus_initialized = true;
    }
    return err;
}

void release_bus_locked()
{
    if (!g_bus_initialized) return;
    const esp_err_t err = spi_bus_free(sd_spi_host());
    if (err == ESP_OK) {
        g_bus_initialized = false;
    } else {
        ESP_LOGW(kTag, "Could not release SD SPI bus: %s", esp_err_to_name(err));
    }
}

/* ESP-IDF 6.1.1's SDSPI deinit path reconfigures CS as an input using
 * gpio_config() while the pin is still reserved by the SDSPI driver. That
 * produces a false "conflict found" warning during card-init failure and
 * unmount. Resetting CS first releases that reservation; the card is no
 * longer being accessed when this callback is invoked. */
esp_err_t remove_sdspi_device(int handle)
{
    const esp_err_t reset_err = gpio_reset_pin(static_cast<gpio_num_t>(CONFIG_OHR_SD_PIN_CS));
    const esp_err_t remove_err = sdspi_host_remove_device(handle);
    return remove_err != ESP_OK ? remove_err : reset_err;
}

esp_err_t mount_locked()
{
    if (g_mounted) return ESP_OK;
    if (!configured()) return ESP_ERR_INVALID_STATE;

    esp_err_t err = initialize_bus_locked();
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "SD SPI bus unavailable: %s", esp_err_to_name(err));
        return err;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = CONFIG_OHR_SD_SPI_HOST;
    host.deinit_p = remove_sdspi_device;

    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = sd_spi_host();
    slot.gpio_cs = static_cast<gpio_num_t>(CONFIG_OHR_SD_PIN_CS);

    const esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = static_cast<int>(kMaxOpenFiles),
        .allocation_unit_size = kAllocationUnit,
        .disk_status_check_enable = false,
        .use_one_fat = false,
    };

    err = esp_vfs_fat_sdspi_mount(kMountPoint, &host, &slot, &mount_config, &g_card);
    if (err != ESP_OK) {
        g_card = nullptr;
        /* Also covers early failures that occur before the SDSPI driver's
         * deinit callback is installed/invoked. */
        const esp_err_t reset_err = gpio_reset_pin(static_cast<gpio_num_t>(CONFIG_OHR_SD_PIN_CS));
        if (reset_err != ESP_OK) {
            ESP_LOGW(kTag, "Could not reset SD CS GPIO: %s", esp_err_to_name(reset_err));
        }
        release_bus_locked();
        return err;
    }

    g_mounted = true;
    ESP_LOGI(kTag, "SD card mounted at %s", kMountPoint);
    return ESP_OK;
}

}  // namespace

esp_err_t start()
{
    if (!configured()) {
        ESP_LOGW(kTag, "SD card pins are not configured; SD storage disabled");
        return ESP_OK;
    }

    const esp_err_t err = mount();
    if (err != ESP_OK) {
        /* SD storage is optional. Keep boot successful so a card can be
         * inserted later and mounted from the CLI. */
        ESP_LOGW(kTag, "SD card not mounted at startup: %s", esp_err_to_name(err));
    }
    return ESP_OK;
}

esp_err_t mount()
{
    std::scoped_lock lock(g_mutex);
    return mount_locked();
}

esp_err_t unmount()
{
    std::scoped_lock lock(g_mutex);
    if (!g_mounted || !g_card) return ESP_ERR_INVALID_STATE;
    if (has_open_files_locked()) return ESP_ERR_INVALID_STATE;

    const esp_err_t err = esp_vfs_fat_sdcard_unmount(kMountPoint, g_card);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "SD card unmount failed: %s", esp_err_to_name(err));
        return err;
    }

    g_card = nullptr;
    g_mounted = false;
    /* The deinit callback above already releases CS. Reset it once more in
     * case an earlier driver failure left the GPIO configured. */
    gpio_reset_pin(static_cast<gpio_num_t>(CONFIG_OHR_SD_PIN_CS));
    release_bus_locked();
    ESP_LOGI(kTag, "SD card unmounted");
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

esp_err_t list(std::string_view path, std::vector<Entry> &entries,
               size_t max_entries, bool *truncated)
{
    if (truncated) *truncated = false;
    if (!valid_relative_path(path)) return ESP_ERR_INVALID_ARG;
    std::scoped_lock lock(g_mutex);
    if (!g_mounted) return ESP_ERR_INVALID_STATE;

    const std::string directory = full_path(path);
    DIR *dir = opendir(directory.c_str());
    if (!dir) return errno == ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    entries.clear();
    while (dirent *item = readdir(dir)) {
        if (!std::strcmp(item->d_name, ".") || !std::strcmp(item->d_name, "..")) continue;
        if (max_entries > 0 && entries.size() >= max_entries) {
            if (truncated) *truncated = true;
            break;
        }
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
    if (!mode || !valid_relative_path(path) || path.empty()) {
        errno = EINVAL;
        return nullptr;
    }

    for (const char *p = mode; *p; ++p) {
        if (*p != 'r' && *p != 'w' && *p != 'a' && *p != 'b' &&
            *p != '+' && *p != 'x') {
            errno = EINVAL;
            return nullptr;
        }
    }

    std::scoped_lock lock(g_mutex);
    if (!g_mounted) {
        errno = ENODEV;
        return nullptr;
    }
    auto free_slot = std::find(g_open_files.begin(), g_open_files.end(), nullptr);
    if (free_slot == g_open_files.end()) {
        errno = EMFILE;
        return nullptr;
    }

    const std::string filename = full_path(path);
    FILE *file = std::fopen(filename.c_str(), mode);
    if (file) *free_slot = file;
    return file;
}

esp_err_t close_file(FILE *file)
{
    if (!file) return ESP_ERR_INVALID_ARG;
    std::scoped_lock lock(g_mutex);
    const auto slot = std::find(g_open_files.begin(), g_open_files.end(), file);
    if (slot == g_open_files.end()) return ESP_ERR_INVALID_ARG;

    const int err = std::fclose(file);
    *slot = nullptr;
    return err == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t read_file(std::string_view path, std::vector<uint8_t> &data, size_t max_size)
{
    FILE *file = open_file(path, "rb");
    if (!file) return errno == ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    data.clear();
    uint8_t buffer[4096];
    while (true) {
        const size_t count = std::fread(buffer, 1, sizeof(buffer), file);
        // data would overrun max_size, take only portion that fits and return
        if (max_size != 0 && data.size() + count > max_size) {
            close_file(file);
            // copy remaining `max_size`-current_size bytes into `data`
            data.insert(data.end(), buffer, buffer + (max_size - data.size()));
            return ESP_ERR_INVALID_SIZE;
        }
        data.insert(data.end(), buffer, buffer + count);
        if (count < sizeof(buffer)) {
            const bool failed = std::ferror(file);
            const esp_err_t close_err = close_file(file);
            return failed || close_err != ESP_OK ? ESP_FAIL : ESP_OK;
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
    const esp_err_t close_error = close_file(file);
    return written == size && flush_error == 0 && close_error == ESP_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t append_file(std::string_view path, const void *data, size_t size)
{
    if (size && !data) return ESP_ERR_INVALID_ARG;
    FILE *file = open_file(path, "ab");
    if (!file) return ESP_FAIL;
    const size_t written = std::fwrite(data, 1, size, file);
    const int flush_error = std::fflush(file);
    const esp_err_t close_error = close_file(file);
    return written == size && flush_error == 0 && close_error == ESP_OK ? ESP_OK : ESP_FAIL;
}

}  // namespace storage
