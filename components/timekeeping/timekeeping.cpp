#include "timekeeping.hpp"

#include <sys/time.h>

#include <atomic>
#include <cstdint>

#include "config_store.hpp"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ipv4.hpp"

#include <string>

namespace timekeeping {
namespace {

constexpr const char *kTag = "time";
constexpr uint32_t kSyncIntervalMs = 60 * 60 * 1000; // 1 hour

TaskHandle_t g_task;
std::atomic<std::time_t> g_last_sync;       /* 0 if never */

/* Empty means no server. */
const char *check_server(std::string_view s)
{
    if (s.empty() || cfg::is_hostname(s) || cfg::is_host_address(s)) {
        return nullptr;
    }
    return "must be a host name or an IPv4 address";
}

constexpr size_t kServerMaxLength = 253;

constexpr cfg::Item kItems[] = {
    {.key = "ntp_server", .type = cfg::Type::Str,
     .min = 0, .max = kServerMaxLength, .check = check_server},
};

/* Runs in the TCP/IP task, after the system time has been set. */
void on_sync(struct timeval *time)
{
    g_last_sync = time->tv_sec;
    ESP_LOGI(kTag, "System time set from NTP");
}

/* Have the task start again with the current setting. Safe from any task. */
void restart()
{
    xTaskNotifyGive(g_task);
}

void on_address(void *, esp_event_base_t, int32_t id, void *)
{
    if (id == IP_EVENT_STA_GOT_IP || id == IP_EVENT_ETH_GOT_IP) {
        restart();      /* sync now rather than at the next retry */
    }
}

/* The only task that starts and stops NTP. */
void time_task(void *)
{
    bool running = false;
    static std::string server;      /* lwIP keeps the pointer */
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (running) {
            esp_netif_sntp_deinit();
            running = false;
        }
        server = cfg::store().get<std::string>(kNtpServer).value();
        if (server.empty()) {
            continue;
        }
        esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(server.c_str());
        config.sync_cb = on_sync;
        config.wait_for_sync = false;
        esp_sntp_set_sync_interval(kSyncIntervalMs);
        const esp_err_t err = esp_netif_sntp_init(&config);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "Could not start NTP: %s", esp_err_to_name(err));
            continue;
        }
        running = true;
    }
}

}  // namespace

esp_err_t start()
{
    // TODO right size this task's stack depth
    if (xTaskCreate(time_task, "time", 4096, nullptr, tskIDLE_PRIORITY + 2, &g_task) != pdPASS) {
    // if (xTaskCreateWithCaps(time_task, "time", 4096, nullptr, tskIDLE_PRIORITY + 2, &g_task, MALLOC_CAP_SPIRAM) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = cfg::store().add_module(
        {.name = "time", .items = kItems, .on_change = restart});
    if (err == ESP_OK) {
        // TODO check to make sure this is not getting called too much, there is an event IP_EVENT_TX_RX that is fired for every packet
        err = esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, on_address, nullptr);
    }
    if (err == ESP_OK) {
        restart();
    }
    return err;
}

std::optional<std::time_t> last_sync()
{
    const std::time_t time = g_last_sync;
    return time == 0 ? std::nullopt : std::optional(time);
}

}  // namespace timekeeping
