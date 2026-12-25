/* Serial commands for checking the SD card. */
#include "sd_console.hpp"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "esp_timer.h"
#include "sd_card.hpp"
#include "sd_log.hpp"
#include "sd_wav.hpp"

namespace sd_console {
namespace {

constexpr size_t kChunk = 4096;
constexpr int kBenchSize = 1024 * 1024;
constexpr const char *kBenchPath = "bench.tmp";

void report(esp_err_t err)
{
    printf("%s\n", err == ESP_OK ? "OK" : esp_err_to_name(err));
}

void status()
{
    const sd::State state = sd::state();
    const auto space = sd::space();
    if (state == sd::State::Ready && space) {
        printf("Ready: %" PRIu64 " KB free of %" PRIu64 " KB\n",
               space->free_bytes / 1024, space->total_bytes / 1024);
    } else {
        printf("%s\n", state == sd::State::BadFilesystem ? "Unsupported file system" : "No card");
    }
    printf("Log messages dropped: %" PRIu32 "\n", sd::log_dropped());
}

void print_entry(std::string_view name, bool is_dir, uint32_t size)
{
    const int length = static_cast<int>(name.size());
    if (is_dir) {
        printf("  %.*s/\n", length, name.data());
    } else {
        printf("  %.*s  %" PRIu32 "\n", length, name.data(), size);
    }
}

void cat(std::string_view path)
{
    auto file = sd::File::open(path, sd::Mode::Read);
    if (!file) {
        report(file.error());
        return;
    }
    std::byte buffer[128];
    esp_err_t err = ESP_OK;
    while (true) {
        const auto got = file->read(buffer);
        if (!got || *got == 0) {
            err = got ? ESP_OK : got.error();
            break;
        }
        fwrite(buffer, 1, *got, stdout);
    }
    printf("\n");
    report(err);
}

/* Stream a WAV file the way playback will, and time it. */
void wav(std::string_view path)
{
    auto reader = sd::WavReader::open(path);
    if (!reader) {
        report(reader.error());
        return;
    }
    const sd::WavFormat &format = reader->format();
    printf("%" PRIu32 " Hz, %u channel(s), %u bit, %" PRIu32 " bytes\n",
           format.sample_rate, format.channels, format.bits_per_sample, reader->data_bytes());

    const sd::DmaBuffer buffer(kChunk);
    esp_err_t err = buffer ? ESP_OK : ESP_ERR_NO_MEM;
    size_t total = 0;
    const int64_t start = esp_timer_get_time();
    int64_t worst = 0;
    while (err == ESP_OK) {
        const int64_t before = esp_timer_get_time();
        const auto got = reader->read(buffer.span());
        worst = std::max(worst, esp_timer_get_time() - before);
        if (!got) {
            err = got.error();
        } else if (*got == 0) {
            break;
        } else {
            total += *got;
        }
    }
    printf("Read %u bytes in %" PRId64 " ms, slowest chunk %" PRId64 " us\n",
           static_cast<unsigned>(total), (esp_timer_get_time() - start) / 1000, worst);
    report(err);
}

/* Time writing, or reading back, the benchmark file. */
bool bench_pass(std::span<std::byte> buffer, bool writing)
{
    auto file = sd::File::open(kBenchPath, writing ? sd::Mode::Write : sd::Mode::Read);
    if (!file) {
        report(file.error());
        return false;
    }
    esp_err_t err = ESP_OK;
    const int64_t start = esp_timer_get_time();
    int64_t worst = 0;
    for (int done = 0; err == ESP_OK && done < kBenchSize; done += kChunk) {
        const int64_t before = esp_timer_get_time();
        if (writing) {
            err = file->write(buffer);
        } else {
            const auto got = file->read(buffer);
            err = got && *got == kChunk ? ESP_OK : ESP_FAIL;
        }
        worst = std::max(worst, esp_timer_get_time() - before);
    }
    const esp_err_t close_err = file->close();
    err = err != ESP_OK ? err : close_err;
    const int64_t us = esp_timer_get_time() - start;
    printf("%s: %" PRId64 " KB/s, slowest chunk %" PRId64 " us, %s\n",
           writing ? "write" : "read",
           static_cast<int64_t>(kBenchSize) * 1000000 / 1024 / (us ? us : 1),
           worst, esp_err_to_name(err));
    return true;
}

void bench()
{
    const sd::DmaBuffer buffer(kChunk);
    if (!buffer) {
        report(ESP_ERR_NO_MEM);
        return;
    }
    std::memset(buffer.data(), 0x5a, buffer.size());
    if (bench_pass(buffer.span(), true)) {
        bench_pass(buffer.span(), false);
    }
    sd::remove(kBenchPath);
}

void write_line(std::string_view args, sd::Mode mode)
{
    const size_t space = args.find(' ');
    const std::string_view path = args.substr(0, space);
    const std::string_view text =
        space == std::string_view::npos ? "" : args.substr(space + 1);

    auto file = sd::File::open(path, mode);
    if (!file) {
        report(file.error());
        return;
    }
    esp_err_t err = file->write(text);
    if (err == ESP_OK) {
        err = file->write("\n");
    }
    const esp_err_t close_err = file->close();
    report(err != ESP_OK ? err : close_err);
}

}  // namespace

void run(std::string_view line)
{
    const size_t space = line.find(' ');
    const std::string_view command = line.substr(0, space);
    const bool has_args = space != std::string_view::npos;
    const std::string_view args = has_args ? line.substr(space + 1) : "";

    if (command == "status") {
        status();
    } else if (command == "ls") {
        report(sd::list(args, print_entry));
    } else if (command == "cat" && has_args) {
        cat(args);
    } else if (command == "rm" && has_args) {
        report(sd::remove(args));
    } else if (command == "wav" && has_args) {
        wav(args);
    } else if (command == "bench") {
        bench();
    } else if (command == "log" && has_args) {
        sd::log("%.*s", static_cast<int>(args.size()), args.data());
        printf("Queued (only kept if set 300 1)\n");
    } else if (command == "write" && has_args) {
        write_line(args, sd::Mode::Write);
    } else if (command == "append" && has_args) {
        write_line(args, sd::Mode::Append);
    } else {
        printf("sd status | ls [dir] | cat <path> | write <path> <text> |\n"
               "  append <path> <text> | rm <path> | wav <path> | log <text> | bench\n");
    }
}

}  // namespace sd_console
