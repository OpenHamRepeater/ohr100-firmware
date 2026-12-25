#include "sd_log.hpp"

#include <atomic>
#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"
#include "sd_card.hpp"

namespace sd {
namespace {

constexpr const char *kPath = "logs/system.log";
constexpr const char *kOldPath = "logs/system.log.1";
constexpr uint32_t kRotateAt = 1024 * 1024;
constexpr size_t kLineSize = 200;
constexpr size_t kQueueBytes = 8192;
constexpr int kBatchMs = 1000;      /* group writes to reduce card wear */

RingbufHandle_t g_queue;
std::atomic<bool> g_enabled;
std::atomic<uint32_t> g_dropped;

std::expected<File, esp_err_t> open_log()
{
    auto file = File::open(kPath, Mode::Append);
    if (file && file->size().value_or(0) >= kRotateAt) {
        file->close();
        remove(kOldPath);
        rename(kPath, kOldPath);
        file = File::open(kPath, Mode::Append);
    }
    return file;
}

void log_task(void *)
{
    size_t len = 0;
    void *line = nullptr;
    while (true) {
        if (!line) {
            line = xRingbufferReceive(g_queue, &len, portMAX_DELAY);
        }
        vTaskDelay(pdMS_TO_TICKS(kBatchMs));

        /* Without a card, leave messages queued and try again later. */
        auto file = open_log();
        if (!file) {
            continue;
        }
        while (line) {
            if (file->write(std::string_view(static_cast<char *>(line), len)) != ESP_OK) {
                g_dropped++;
            }
            vRingbufferReturnItem(g_queue, line);
            line = xRingbufferReceive(g_queue, &len, 0);
        }
    }   /* the file is closed, and so committed to the card, here */
}

}  // namespace

void log(const char *fmt, ...)
{
    if (!g_enabled || !g_queue) {
        return;
    }
    char line[kLineSize];
    const int64_t ms = esp_timer_get_time() / 1000;
    /* No clock yet, so stamp with seconds since boot. */
    const int n = snprintf(line, sizeof(line), "[%" PRId64 ".%03d] ", ms / 1000, int(ms % 1000));
    va_list args;
    va_start(args, fmt);
    vsnprintf(line + n, sizeof(line) - n, fmt, args);
    va_end(args);

    size_t len = strlen(line);
    for (size_t i = 0; i < len; i++) {
        if (line[i] == '\n' || line[i] == '\r') {
            line[i] = ' ';
        }
    }
    if (len > sizeof(line) - 2) {
        len = sizeof(line) - 2;
    }
    line[len++] = '\n';
    if (xRingbufferSend(g_queue, line, len, 0) != pdTRUE) {
        g_dropped++;
    }
}

esp_err_t log_start()
{
    g_queue = xRingbufferCreate(kQueueBytes, RINGBUF_TYPE_NOSPLIT);
    if (!g_queue || xTaskCreate(log_task, "sd_log", 4096, nullptr, 1, nullptr) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void log_set_enabled(bool enabled)
{
    g_enabled = enabled;
}

uint32_t log_dropped()
{
    return g_dropped;
}

}  // namespace sd
