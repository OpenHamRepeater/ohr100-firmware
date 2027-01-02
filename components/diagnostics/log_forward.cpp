/*
 * ESP_LOG calls can come from any task, including the ones that run the network
 * and the SD card, often on small stacks. So the hook only queues the text, and
 * one task does the slow work. If the queue fills, messages are dropped and
 * counted rather than making the caller wait.
 */
#include "log_forward.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

#include "diagnostics.hpp"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"
#include "log_line.hpp"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "storage.hpp"

namespace diagnostics {
namespace {

constexpr const char *kTag = "logfwd";
constexpr size_t kQueueBytes = 8 * 1024;
constexpr size_t kDiskBatch = 4 * 1024;
constexpr TickType_t kResolveRetry = pdMS_TO_TICKS(10000);

RingbufHandle_t g_queue;
TaskHandle_t g_task;
vprintf_like_t g_serial;            /* where the log went before */
std::atomic<bool> g_enabled;        /* either destination is on */
std::atomic<unsigned> g_dropped;

/* The destinations, guarded by g_mutex. */
std::mutex g_mutex;
std::string g_path;
std::string g_host;
uint16_t g_port;
unsigned g_udp_generation;          /* counts changes to g_host and g_port */
int g_socket = -1;
sockaddr_in g_address;
bool g_resolved;

void queue_message(const char *format, va_list args)
{
    va_list measure;
    va_copy(measure, args);
    const int length = vsnprintf(nullptr, 0, format, measure);
    va_end(measure);
    if (length <= 0) {
        return;
    }
    const size_t kept = std::min<size_t>(length, kMaxLogLine);
    void *space = nullptr;
    if (xRingbufferSendAcquire(g_queue, &space, kept + 1, 0) != pdTRUE) {
        g_dropped++;
        return;
    }
    char *text = static_cast<char *>(space);
    vsnprintf(text, kept + 1, format, args);
    if (kept < static_cast<size_t>(length)) {
        text[kept - 1] = '\n';      /* do not run into the next message */
    }
    xRingbufferSendComplete(g_queue, space);
}

int log_hook(const char *format, va_list args)
{
    /* Messages caused by forwarding must not be forwarded, or a failing card
     * or network would feed itself. */
    if (g_enabled && xTaskGetCurrentTaskHandle() != g_task) {
        va_list copy;
        va_copy(copy, args);
        queue_message(format, copy);
        va_end(copy);
    }
    return g_serial(format, args);
}

/* Caller holds g_mutex. */
void update_enabled()
{
    g_enabled = !g_path.empty() || g_port != 0;
}

/* Look up a host name, without holding g_mutex as this can take seconds. */
void resolve()
{
    std::string host;
    unsigned generation;
    {
        const std::scoped_lock lock(g_mutex);
        if (g_port == 0 || g_resolved) {
            return;
        }
        host = g_host;
        generation = g_udp_generation;
    }
    static TickType_t last_attempt;
    static unsigned last_generation;
    const TickType_t now = xTaskGetTickCount();
    if (generation == last_generation && now - last_attempt < kResolveRetry) {
        return;
    }
    const bool first = generation != last_generation;
    last_attempt = now;
    last_generation = generation;

    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo *found = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &found) != 0 || !found) {
        if (first) {
            ESP_LOGW(kTag, "Cannot resolve %s, will keep trying", host.c_str());
        }
        return;
    }
    {
        const std::scoped_lock lock(g_mutex);
        if (generation == g_udp_generation) {
            g_address.sin_addr = reinterpret_cast<sockaddr_in *>(found->ai_addr)->sin_addr;
            g_resolved = true;
        }
    }
    freeaddrinfo(found);
}

void write_disk(std::string &batch)
{
    if (batch.empty()) {
        return;
    }
    const std::scoped_lock lock(g_mutex);
    /* Opened and closed each time, so the card can be unmounted and little is
     * lost on a power cut. */
    if (!g_path.empty() &&
        storage::append_file(g_path, batch.data(), batch.size()) != ESP_OK) {
        ESP_LOGW(kTag, "Cannot write %s, logging to disk is off", g_path.c_str());
        g_path.clear();
        update_enabled();
    }
    batch.clear();
}

void send_udp(std::string_view line)
{
    const std::scoped_lock lock(g_mutex);
    if (g_port != 0 && g_resolved) {
        /* Best effort: with no route the line is lost. */
        sendto(g_socket, line.data(), line.size(), MSG_DONTWAIT,
               reinterpret_cast<const sockaddr *>(&g_address), sizeof(g_address));
    }
}

void forward_task(void *)
{
    LineAssembler assembler;
    std::string batch;
    const LineAssembler::Emit emit = [&batch](std::string_view line) {
        send_udp(line);
        batch += line;
        if (batch.size() >= kDiskBatch) {
            write_disk(batch);
        }
    };
    while (true) {
        size_t size = 0;
        void *item = xRingbufferReceive(g_queue, &size, pdMS_TO_TICKS(1000));
        resolve();
        /* Take everything waiting, to write the card once for all of it. */
        for (int count = 0; item; count++) {
            assembler.feed({static_cast<const char *>(item), size - 1}, emit);
            vRingbufferReturnItem(g_queue, item);
            item = count < 64 ? xRingbufferReceive(g_queue, &size, 0) : nullptr;
        }
        if (const unsigned dropped = g_dropped.exchange(0)) {
            assembler.feed("\n(" + std::to_string(dropped) + " log messages dropped)\n", emit);
        }
        write_disk(batch);
    }
}

}  // namespace

esp_err_t start()
{
    g_queue = xRingbufferCreate(kQueueBytes, RINGBUF_TYPE_NOSPLIT);
    if (!g_queue ||
        xTaskCreate(forward_task, "log_forward", 6144, nullptr, 2, &g_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    g_serial = esp_log_set_vprintf(log_hook);
    return ESP_OK;
}

esp_err_t set_disk_log(std::string_view path)
{
    if (!path.empty()) {
        if (!storage::available()) {
            return ESP_ERR_INVALID_STATE;
        }
        /* Creates the file, and shows now whether it can be written. */
        const esp_err_t err = storage::append_file(path, nullptr, 0);
        if (err != ESP_OK) {
            return err;
        }
    }
    const std::scoped_lock lock(g_mutex);
    g_path = path;
    update_enabled();
    return ESP_OK;
}

esp_err_t set_udp_log(std::string_view host, uint16_t port)
{
    const std::scoped_lock lock(g_mutex);
    const bool on = !host.empty() && port != 0;
    if (on && g_socket < 0) {
        g_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (g_socket < 0) {
            return ESP_FAIL;        /* no sockets left */
        }
        const int yes = 1;
        setsockopt(g_socket, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    } else if (!on && g_socket >= 0) {
        close(g_socket);
        g_socket = -1;
    }
    g_host = on ? std::string(host) : std::string();
    g_port = on ? port : 0;
    g_address = {};
    g_address.sin_family = AF_INET;
    g_address.sin_port = htons(g_port);
    g_resolved = false;
    g_udp_generation++;
    update_enabled();
    return ESP_OK;
}

}  // namespace diagnostics
