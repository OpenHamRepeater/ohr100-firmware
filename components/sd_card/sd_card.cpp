#include "sd_card.hpp"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "driver/sdspi_host.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

namespace sd {
namespace {

constexpr const char *kTag = "sd";
constexpr const char *kMountPoint = "/sdcard";
constexpr size_t kMaxPath = 255;
constexpr int kPollMs = 2000;
/* Without card detect, finding a card means a full mount attempt, and IDF
 * logs a line on every one, so try less often. */
constexpr int kRetryMs = CONFIG_SD_PIN_CD >= 0 ? kPollMs : 10000;

/* g_mutex guards g_card and g_users, and changes to g_state. */
std::mutex g_mutex;
sdmmc_card_t *g_card;           /* not null while mounted */
std::atomic<State> g_state{State::NotPresent};
int g_users;                    /* open files and running operations */
bool g_started;

esp_err_t mount_card()
{
    esp_vfs_fat_mount_config_t mount = {};
    mount.format_if_mount_failed = false;    /* never erase someone's card */
    mount.max_files = 6;
    mount.allocation_unit_size = 16 * 1024;
#if CONFIG_SD_BUS_SPI
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.max_freq_khz = CONFIG_SD_FREQ_KHZ;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = static_cast<spi_host_device_t>(host.slot);
    slot.gpio_cs = static_cast<gpio_num_t>(CONFIG_SD_PIN_D3);
    return esp_vfs_fat_sdspi_mount(kMountPoint, &host, &slot, &mount, &g_card);
#else
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = CONFIG_SD_FREQ_KHZ;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk = static_cast<gpio_num_t>(CONFIG_SD_PIN_CLK);
    slot.cmd = static_cast<gpio_num_t>(CONFIG_SD_PIN_CMD);
    slot.d0 = static_cast<gpio_num_t>(CONFIG_SD_PIN_D0);
#if CONFIG_SD_BUS_SDMMC_4BIT
    slot.width = 4;
    slot.d1 = static_cast<gpio_num_t>(CONFIG_SD_PIN_D1);
    slot.d2 = static_cast<gpio_num_t>(CONFIG_SD_PIN_D2);
    slot.d3 = static_cast<gpio_num_t>(CONFIG_SD_PIN_D3);
#else
    slot.width = 1;
#endif
    /* A backup only: fit external 10k pull-ups. */
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    return esp_vfs_fat_sdmmc_mount(kMountPoint, &host, &slot, &mount, &g_card);
#endif
}

bool card_inserted()
{
#if CONFIG_SD_PIN_CD >= 0
    return gpio_get_level(static_cast<gpio_num_t>(CONFIG_SD_PIN_CD)) == 0;
#else
    return true;    /* unknown, so just try */
#endif
}

void set_state(State state)
{
    static constexpr const char *names[] = { "no card", "unsupported file system", "ready" };
    if (state != g_state) {
        ESP_LOGI(kTag, "Card: %s", names[static_cast<int>(state)]);
        g_state = state;
    }
}

/* Mount a new card, or unmount one that has gone. */
void poll_card()
{
    std::scoped_lock lock(g_mutex);
    if (g_card) {
        /* Only probe while idle, so audio streaming is never interrupted.
         * While files are open, removal shows up as read or write errors. */
        if (g_users == 0 && (!card_inserted() || sdmmc_get_status(g_card) != ESP_OK)) {
            esp_vfs_fat_sdcard_unmount(kMountPoint, g_card);
            g_card = nullptr;
            set_state(State::NotPresent);
        }
    } else if (card_inserted()) {
        esp_err_t err = mount_card();
        if (err != ESP_OK) {
            g_card = nullptr;
        }
        set_state(err == ESP_OK ? State::Ready :
                  err == ESP_FAIL ? State::BadFilesystem : State::NotPresent);
    } else {
        set_state(State::NotPresent);
    }
}

void monitor_task(void *)
{
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(state() == State::Ready ? kPollMs : kRetryMs));
        poll_card();
    }
}

/* Keeps the card mounted until release(). */
esp_err_t acquire()
{
    std::scoped_lock lock(g_mutex);
    if (!g_started || !g_card) {
        return ESP_ERR_INVALID_STATE;
    }
    g_users++;
    return ESP_OK;
}

void release()
{
    std::scoped_lock lock(g_mutex);
    g_users--;
}

/* Holds the card mounted for the length of a scope. */
class CardUse {
public:
    CardUse() : error_(acquire()) {}
    ~CardUse()
    {
        if (error_ == ESP_OK) {
            release();
        }
    }
    CardUse(const CardUse &) = delete;
    CardUse &operator=(const CardUse &) = delete;

    esp_err_t error() const { return error_; }
    /* Leave the card held, for a caller that will release() later. */
    void keep() { error_ = ESP_FAIL; }

private:
    esp_err_t error_;
};

esp_err_t from_errno()
{
    return errno == ENOENT ? ESP_ERR_NOT_FOUND :
           errno == ENOMEM ? ESP_ERR_NO_MEM : ESP_FAIL;
}

/* Build the VFS path, refusing anything that could leave the card. */
std::expected<std::string, esp_err_t> full_path(std::string_view path)
{
    while (path.starts_with('/')) {
        path.remove_prefix(1);
    }
    for (std::string_view rest = path; ; ) {
        const size_t slash = rest.find('/');
        if (rest.substr(0, slash) == "..") {
            return std::unexpected(ESP_ERR_INVALID_ARG);
        }
        if (slash == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(slash + 1);
    }
    if (path.find('\0') != std::string_view::npos) {
        return std::unexpected(ESP_ERR_INVALID_ARG);
    }
    if (path.size() + std::string_view(kMountPoint).size() + 1 > kMaxPath) {
        return std::unexpected(ESP_ERR_INVALID_SIZE);
    }
    std::string full = kMountPoint;
    if (!path.empty()) {
        full += '/';
        full += path;
    }
    return full;
}

/* Create every directory in full; with parents_only, skip the last part. */
esp_err_t make_dirs(const std::string &full, bool parents_only)
{
    size_t slash = std::string_view(kMountPoint).size();
    while (slash < full.size()) {
        slash = full.find('/', slash + 1);
        if (slash == std::string::npos) {
            if (parents_only) {
                break;
            }
            slash = full.size();
        }
        if (::mkdir(full.substr(0, slash).c_str(), 0775) != 0 && errno != EEXIST) {
            return from_errno();
        }
    }
    return ESP_OK;
}

}  // namespace

State state()
{
    return g_state;
}

esp_err_t init()
{
    /* Retrying an empty slot would otherwise log errors every few seconds. */
    esp_log_level_set("sdmmc_common", ESP_LOG_NONE);
    esp_log_level_set("sdmmc_sd", ESP_LOG_NONE);
    esp_log_level_set("vfs_fat_sdmmc", ESP_LOG_NONE);

#if CONFIG_SD_PIN_CD >= 0
    gpio_config_t cd = {};
    cd.pin_bit_mask = 1ULL << (CONFIG_SD_PIN_CD & 63);
    cd.mode = GPIO_MODE_INPUT;
    cd.pull_up_en = GPIO_PULLUP_ENABLE;
    esp_err_t cd_err = gpio_config(&cd);
    if (cd_err != ESP_OK) {
        return cd_err;
    }
#endif
#if CONFIG_SD_BUS_SPI
    spi_bus_config_t bus = {};
    bus.sclk_io_num = CONFIG_SD_PIN_CLK;
    bus.mosi_io_num = CONFIG_SD_PIN_CMD;
    bus.miso_io_num = CONFIG_SD_PIN_D0;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = 16 * 1024;
    esp_err_t bus_err = spi_bus_initialize(SDSPI_DEFAULT_HOST, &bus, SDSPI_DEFAULT_DMA);
    if (bus_err != ESP_OK) {
        return bus_err;
    }
#endif

    g_started = true;
    poll_card();
    if (xTaskCreate(monitor_task, "sd_monitor", 4096, nullptr, 2, nullptr) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

std::expected<Space, esp_err_t> space()
{
    CardUse use;
    if (use.error() != ESP_OK) {
        return std::unexpected(use.error());
    }
    Space result{};
    const esp_err_t err = esp_vfs_fat_info(kMountPoint, &result.total_bytes, &result.free_bytes);
    if (err != ESP_OK) {
        return std::unexpected(err);
    }
    return result;
}

DmaBuffer::DmaBuffer(size_t size)
    : data_(static_cast<std::byte *>(
          heap_caps_aligned_alloc(64, size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL))),
      size_(size)
{
}

std::expected<File, esp_err_t> File::open(std::string_view path, Mode mode)
{
    const auto full = full_path(path);
    if (!full) {
        return std::unexpected(full.error());
    }
    CardUse use;
    if (use.error() != ESP_OK) {
        return std::unexpected(use.error());
    }
    if (mode != Mode::Read) {
        if (const esp_err_t err = make_dirs(*full, true); err != ESP_OK) {
            return std::unexpected(err);
        }
    }
    const int flags = mode == Mode::Read  ? O_RDONLY :
                      mode == Mode::Write ? O_WRONLY | O_CREAT | O_TRUNC
                                          : O_WRONLY | O_CREAT | O_APPEND;
    const int fd = ::open(full->c_str(), flags, 0664);
    if (fd < 0) {
        return std::unexpected(from_errno());
    }
    use.keep();     /* released by close() */
    return File(fd);
}

File::File(File &&other) noexcept : fd_(std::exchange(other.fd_, -1)) {}

File &File::operator=(File &&other) noexcept
{
    if (this != &other) {
        close();
        fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
}

std::expected<size_t, esp_err_t> File::read(std::span<std::byte> buffer)
{
    const ssize_t n = ::read(fd_, buffer.data(), buffer.size());
    if (n < 0) {
        return std::unexpected(ESP_FAIL);
    }
    return n;
}

esp_err_t File::write(std::span<const std::byte> data)
{
    while (!data.empty()) {
        const ssize_t n = ::write(fd_, data.data(), data.size());
        if (n <= 0) {
            return ESP_FAIL;    /* card full or gone */
        }
        data = data.subspan(n);
    }
    return ESP_OK;
}

esp_err_t File::seek(uint32_t position)
{
    return lseek(fd_, position, SEEK_SET) == static_cast<off_t>(position) ? ESP_OK : ESP_FAIL;
}

std::expected<uint32_t, esp_err_t> File::size() const
{
    struct stat st;
    if (fstat(fd_, &st) != 0) {
        return std::unexpected(ESP_FAIL);
    }
    return st.st_size;
}

esp_err_t File::sync()
{
    return fsync(fd_) == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t File::close()
{
    if (!is_open()) {
        return ESP_OK;
    }
    const esp_err_t err = ::close(std::exchange(fd_, -1)) == 0 ? ESP_OK : ESP_FAIL;
    release();
    return err;
}

esp_err_t write_file(std::string_view path, std::string_view data)
{
    const std::string tmp = std::string(path) + ".tmp";
    auto file = File::open(tmp, Mode::Write);
    if (!file) {
        return file.error();
    }
    esp_err_t err = file->write(data);
    const esp_err_t close_err = file->close();
    if (err == ESP_OK) {
        err = close_err;
    }
    if (err == ESP_OK) {
        /* FAT cannot rename over a file. */
        err = remove(path);
        if (err == ESP_OK || err == ESP_ERR_NOT_FOUND) {
            err = rename(tmp, path);
        }
    }
    return err;
}

esp_err_t mkdir(std::string_view path)
{
    const auto full = full_path(path);
    if (!full) {
        return full.error();
    }
    CardUse use;
    return use.error() != ESP_OK ? use.error() : make_dirs(*full, false);
}

esp_err_t remove(std::string_view path)
{
    const auto full = full_path(path);
    if (!full) {
        return full.error();
    }
    CardUse use;
    if (use.error() != ESP_OK) {
        return use.error();
    }
    return unlink(full->c_str()) == 0 ? ESP_OK : from_errno();
}

esp_err_t rename(std::string_view from, std::string_view to)
{
    const auto full_from = full_path(from);
    const auto full_to = full_path(to);
    if (!full_from || !full_to) {
        return !full_from ? full_from.error() : full_to.error();
    }
    CardUse use;
    if (use.error() != ESP_OK) {
        return use.error();
    }
    return ::rename(full_from->c_str(), full_to->c_str()) == 0 ? ESP_OK : from_errno();
}

esp_err_t list(std::string_view path, const ListCallback &callback)
{
    const auto full = full_path(path);
    if (!full) {
        return full.error();
    }
    CardUse use;
    if (use.error() != ESP_OK) {
        return use.error();
    }
    const std::unique_ptr<DIR, int (*)(DIR *)> dir(opendir(full->c_str()), closedir);
    if (!dir) {
        return from_errno();
    }
    std::string child;
    while (const dirent *entry = readdir(dir.get())) {
        struct stat st = {};
        child.assign(*full).append("/").append(entry->d_name);
        stat(child.c_str(), &st);
        callback(entry->d_name, entry->d_type == DT_DIR, st.st_size);
    }
    return ESP_OK;
}

}  // namespace sd
