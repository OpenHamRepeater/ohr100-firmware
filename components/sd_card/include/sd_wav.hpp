/* PCM WAV files, read and written in DMA-friendly chunks. */
#pragma once

#include "sd_card.hpp"

namespace sd {

struct WavFormat {
    uint32_t sample_rate;
    uint16_t channels;
    uint16_t bits_per_sample;
};

class WavReader {
public:
    static std::expected<WavReader, esp_err_t> open(std::string_view path);

    const WavFormat &format() const { return format_; }
    uint32_t data_bytes() const { return data_len_; }

    /* Read the next chunk of sample data. The buffer must be at least 512
     * bytes; use a multiple of 512 in a DmaBuffer. The first chunk may be
     * short so that later reads are sector aligned, and a chunk can end
     * mid-frame, so treat the data as a byte stream. Returns 0 at the end. */
    std::expected<size_t, esp_err_t> read(std::span<std::byte> buffer);

private:
    WavReader() = default;
    esp_err_t parse_header();

    File file_;
    WavFormat format_{};
    uint32_t data_start_ = 0;
    uint32_t data_len_ = 0;
    uint32_t pos_ = 0;      /* bytes of sample data read */
};

/* Finishes the header when destroyed. */
class WavWriter {
public:
    static std::expected<WavWriter, esp_err_t> create(std::string_view path,
                                                      const WavFormat &format);

    WavWriter(WavWriter &&) noexcept = default;
    WavWriter &operator=(WavWriter &&other) noexcept;
    ~WavWriter() { close(); }

    /* Append sample data. Multiples of 512 bytes avoid extra copies. */
    esp_err_t write(std::span<const std::byte> data);
    /* Update the header so a recording survives a power cut up to this point. */
    esp_err_t sync();
    esp_err_t close();

private:
    WavWriter() = default;
    esp_err_t write_header();

    File file_;
    WavFormat format_{};
    uint32_t data_len_ = 0;
};

}  // namespace sd
