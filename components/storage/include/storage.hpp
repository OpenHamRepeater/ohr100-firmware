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

/* Mounts the optional SD card. An absent/unconfigured card is not fatal to
 * firmware startup; start() returns ESP_OK and available() remains false. */
esp_err_t start();
bool available();
Space sd_space();
esp_err_t list(std::string_view path, std::vector<Entry> &entries);

/* path is relative to the SD root; absolute paths and traversal are rejected.
 * Modes are "rb", "wb", and "ab" (plus their standard stdio variants).
 * A returned stream owns its file descriptor and should be closed by caller. */
FILE *open_file(std::string_view path, const char *mode);
esp_err_t read_file(std::string_view path, std::vector<uint8_t> &data);
esp_err_t write_file(std::string_view path, const void *data, size_t size);
esp_err_t append_file(std::string_view path, const void *data, size_t size);

/* Register the lsblk and ls CLI commands. */
bool register_cli_commands(nexus::CommandRegistry &registry);

}  // namespace storage
