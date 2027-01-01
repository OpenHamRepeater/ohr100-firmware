/*
 * SD-card-backed general file storage.
 *
 * Files are exposed through the ESP-IDF VFS/FAT layer. Callers can keep a
 * FILE* open and use fread/fwrite in suitably sized blocks (e.g. 8-32 KiB)
 * for continuous I2S audio without loading the whole file into RAM.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "esp_err.h"
#include "command_registry.hpp"

namespace storage {

inline constexpr char kMountPoint[] = "/sdcard";

struct Space {
    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
    bool mounted = false;
};

struct Entry {
    std::string name;
    uint64_t size_bytes = 0;
    bool directory = false;
};

/* Attempts to mount the optional SD card. A missing/unconfigured card is not
 * fatal to firmware startup; start() always returns ESP_OK. */
esp_err_t start();

/* Explicit lifecycle operations. mount() can be called after inserting a card
 * that was absent during boot. unmount() refuses while streams remain open. */
esp_err_t mount();
esp_err_t unmount();
bool available();
Space sd_space();
esp_err_t list(std::string_view path, std::vector<Entry> &entries,
               size_t max_entries = 0, bool *truncated = nullptr);

/* path is relative to the SD root; absolute paths and traversal are rejected.
 * Modes are "rb", "wb", and "ab" (plus standard stdio variants). Every stream
 * returned here MUST be closed with close_file(), not fclose(), so unmount can
 * reliably detect outstanding users of the filesystem. */
FILE *open_file(std::string_view path, const char *mode);
esp_err_t close_file(FILE *file);
/* Fails with ESP_ERR_INVALID_SIZE if the file is larger than max_size; 0 is unlimited. */
esp_err_t read_file(std::string_view path, std::vector<uint8_t> &data, size_t max_size = 0);
esp_err_t write_file(std::string_view path, const void *data, size_t size);
esp_err_t append_file(std::string_view path, const void *data, size_t size);

/* Register storage CLI commands. */
bool register_cli_commands(nexus::CommandRegistry &registry);

}  // namespace storage
