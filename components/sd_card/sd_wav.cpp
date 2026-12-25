#include "sd_wav.hpp"

#include <cstring>
#include <utility>
#include <vector>

namespace sd {
namespace {

constexpr uint32_t kSector = 512;

/* WAV fields are little-endian, as is the ESP32-S3. */
uint16_t get16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
void put16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }
void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

bool read_exact(File &file, uint8_t *buffer, size_t len)
{
    return file.read(std::as_writable_bytes(std::span(buffer, len))) == len;
}

}  // namespace

esp_err_t WavReader::parse_header()
{
    uint8_t h[16];
    const uint32_t file_size = file_.size().value_or(0);
    if (!read_exact(file_, h, 12) || memcmp(h, "RIFF", 4) != 0 || memcmp(h + 8, "WAVE", 4) != 0) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    bool have_format = false;
    uint32_t pos = 12;
    while (pos + 8 <= file_size) {
        if (file_.seek(pos) != ESP_OK || !read_exact(file_, h, 8)) {
            break;
        }
        uint32_t len = get32(h + 4);
        pos += 8;
        if (memcmp(h, "data", 4) == 0) {
            if (!have_format) {
                break;
            }
            data_start_ = pos;
            data_len_ = len < file_size - pos ? len : file_size - pos;
            return file_.seek(pos);
        }
        if (memcmp(h, "fmt ", 4) == 0) {
            if (len < 16 || !read_exact(file_, h, 16)) {
                break;
            }
            uint16_t tag = get16(h);    /* 1 = PCM, 0xFFFE = extensible */
            format_.channels = get16(h + 2);
            format_.sample_rate = get32(h + 4);
            format_.bits_per_sample = get16(h + 14);
            if ((tag != 1 && tag != 0xfffe) || !format_.channels ||
                !format_.sample_rate || !format_.bits_per_sample) {
                break;
            }
            have_format = true;
        }
        if (len > file_size - pos) {
            break;
        }
        pos += len + (len & 1);     /* chunks are padded to even lengths */
    }
    return ESP_ERR_NOT_SUPPORTED;
}

std::expected<WavReader, esp_err_t> WavReader::open(std::string_view path)
{
    auto file = File::open(path, Mode::Read);
    if (!file) {
        return std::unexpected(file.error());
    }
    WavReader reader;
    reader.file_ = std::move(*file);
    if (const esp_err_t err = reader.parse_header(); err != ESP_OK) {
        return std::unexpected(err);
    }
    return reader;
}

std::expected<size_t, esp_err_t> WavReader::read(std::span<std::byte> buffer)
{
    if (buffer.size() < kSector) {
        return std::unexpected(ESP_ERR_INVALID_ARG);
    }
    size_t n = buffer.size() - buffer.size() % kSector;
    const uint32_t offset = (data_start_ + pos_) % kSector;
    if (offset) {
        n = kSector - offset;   /* get onto a sector boundary */
    }
    if (n > data_len_ - pos_) {
        n = data_len_ - pos_;
    }
    if (n == 0) {
        return 0;
    }
    auto got = file_.read(buffer.first(n));
    if (got) {
        pos_ += *got;
    }
    return got;
}

/* Our header is padded with a JUNK chunk so samples start on a sector. */
esp_err_t WavWriter::write_header()
{
    std::vector<uint8_t> sector(kSector);
    uint8_t *h = sector.data();
    uint16_t frame = format_.channels * ((format_.bits_per_sample + 7) / 8);
    memcpy(h, "RIFF", 4);
    put32(h + 4, kSector - 8 + data_len_);
    memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 16);
    put16(h + 20, 1);
    put16(h + 22, format_.channels);
    put32(h + 24, format_.sample_rate);
    put32(h + 28, format_.sample_rate * frame);
    put16(h + 32, frame);
    put16(h + 34, format_.bits_per_sample);
    memcpy(h + 36, "JUNK", 4);
    put32(h + 40, kSector - 52);
    memcpy(h + kSector - 8, "data", 4);
    put32(h + kSector - 4, data_len_);
    esp_err_t err = file_.seek(0);
    if (err == ESP_OK) {
        err = file_.write(std::as_bytes(std::span(sector)));
    }
    return err;
}

std::expected<WavWriter, esp_err_t> WavWriter::create(std::string_view path,
                                                      const WavFormat &format)
{
    if (!format.channels || !format.sample_rate || !format.bits_per_sample) {
        return std::unexpected(ESP_ERR_INVALID_ARG);
    }
    auto file = File::open(path, Mode::Write);
    if (!file) {
        return std::unexpected(file.error());
    }
    WavWriter writer;
    writer.file_ = std::move(*file);
    writer.format_ = format;
    if (const esp_err_t err = writer.write_header(); err != ESP_OK) {
        writer.file_.close();
        return std::unexpected(err);
    }
    return writer;
}

WavWriter &WavWriter::operator=(WavWriter &&other) noexcept
{
    if (this != &other) {
        close();
        file_ = std::move(other.file_);
        format_ = other.format_;
        data_len_ = other.data_len_;
    }
    return *this;
}

esp_err_t WavWriter::write(std::span<const std::byte> data)
{
    if (!file_.is_open()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (data.size() > UINT32_MAX - kSector - data_len_) {
        return ESP_ERR_INVALID_SIZE;    /* WAV is limited to 4 GB */
    }
    const esp_err_t err = file_.write(data);
    if (err == ESP_OK) {
        data_len_ += data.size();
    }
    return err;
}

esp_err_t WavWriter::sync()
{
    if (!file_.is_open()) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = write_header();
    if (err == ESP_OK) {
        err = file_.seek(kSector + data_len_);
    }
    if (err == ESP_OK) {
        err = file_.sync();
    }
    return err;
}

esp_err_t WavWriter::close()
{
    if (!file_.is_open()) {
        return ESP_OK;
    }
    const esp_err_t err = write_header();
    const esp_err_t close_err = file_.close();
    return err != ESP_OK ? err : close_err;
}

}  // namespace sd
