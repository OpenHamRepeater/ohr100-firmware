/*
 * SD card with a FAT16/FAT32 file system. exFAT is not supported.
 *
 * Paths are relative to the card's root, e.g. "audio/id.wav". The card is
 * mounted automatically, including when inserted later.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string_view>

#include "esp_err.h"

namespace sd {

enum class State {
    NotPresent,     /* no card, or it does not respond */
    BadFilesystem,  /* card responds, but FAT could not be mounted */
    Ready,
};

enum class Mode {
    Read,           /* existing file */
    Write,          /* create or truncate */
    Append,         /* create or append */
};

struct Space {
    uint64_t total_bytes;
    uint64_t free_bytes;
};

/* Start the driver and try to mount. A missing card is not an error. */
esp_err_t init();
State state();
std::expected<Space, esp_err_t> space();

/* A buffer the SD and I2S peripherals can use directly (internal, DMA-capable).
 * Check it before use: allocation can fail. */
class DmaBuffer {
public:
    explicit DmaBuffer(size_t size);

    explicit operator bool() const { return data_ != nullptr; }
    std::byte *data() const { return data_.get(); }
    size_t size() const { return data_ ? size_ : 0; }
    std::span<std::byte> span() const { return {data(), size()}; }

private:
    struct Free {
        void operator()(std::byte *p) const { std::free(p); }
    };
    std::unique_ptr<std::byte, Free> data_;
    size_t size_;
};

/* An open file, closed automatically. While one exists the card stays mounted.
 * Use each File from one task at a time. */
class File {
public:
    /* Parent directories are created for Write and Append.
     * ESP_ERR_INVALID_STATE with no card, ESP_ERR_NOT_FOUND if missing. */
    static std::expected<File, esp_err_t> open(std::string_view path, Mode mode);

    File() = default;                   /* not open */
    File(File &&other) noexcept;
    File &operator=(File &&other) noexcept;
    ~File() { close(); }

    bool is_open() const { return fd_ >= 0; }

    /* Unbuffered: whole 512-byte sectors, at a sector-aligned file position, go
     * straight into a DMA-capable buffer. Returns 0 at end of file. */
    std::expected<size_t, esp_err_t> read(std::span<std::byte> buffer);
    esp_err_t write(std::span<const std::byte> data);
    esp_err_t write(std::string_view text) { return write(std::as_bytes(std::span(text))); }
    esp_err_t seek(uint32_t position);
    std::expected<uint32_t, esp_err_t> size() const;
    esp_err_t sync();
    /* Call this rather than relying on the destructor if errors matter. */
    esp_err_t close();

private:
    explicit File(int fd) : fd_(fd) {}
    int fd_ = -1;
};

/* Replace a whole file, writing to "<path>.tmp" first. */
esp_err_t write_file(std::string_view path, std::string_view data);

esp_err_t mkdir(std::string_view path);     /* including parents */
esp_err_t remove(std::string_view path);
esp_err_t rename(std::string_view from, std::string_view to);

/* Calls back for each entry; "" is the root. Entries are not collected into a
 * vector, so a huge directory cannot exhaust memory. */
using ListCallback = std::function<void(std::string_view name, bool is_dir, uint32_t size)>;
esp_err_t list(std::string_view path, const ListCallback &callback);

}  // namespace sd
