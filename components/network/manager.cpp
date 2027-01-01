/* One task owns the radio and follows what Policy decides. */
#include "network.hpp"

#include <cstdio>
#include <mutex>
#include <optional>

#include "captive_dns.hpp"
#include "config_store.hpp"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "policy.hpp"
#include "radio.hpp"
#include "settings.hpp"

namespace net {
namespace {

constexpr const char *kTag = "network";
constexpr int kTickMs = 500;

enum class Message { SettingsChanged, Connected, Disconnected };

struct Settings {
    std::string ssid, password, ap_password;
    IpConfig ip;
    ApMode mode = ApMode::Fallback;
};

QueueHandle_t g_queue;
std::mutex g_status_mutex;
Status g_status;

int64_t now_ms()
{
    return esp_timer_get_time() / 1000;
}

Settings load()
{
    const cfg::Store &config = cfg::store();
    return {
        .ssid = config.get<std::string>(kSsid).value(),
        .password = config.get<std::string>(kPassword).value(),
        .ap_password = config.get<std::string>(kApPassword).value(),
        .ip = {.ip = config.get<cfg::Ip4>(kIp).value().address,
               .gateway = config.get<cfg::Ip4>(kGateway).value().address,
               .dns = config.get<cfg::Ip4>(kDns).value().address,
               .prefix = static_cast<uint8_t>(config.get<int32_t>(kNetmask).value())},
        .mode = static_cast<ApMode>(config.get<int32_t>(kApMode).value()),
    };
}

void post(Message message)
{
    if (g_queue && xQueueSend(g_queue, &message, 0) != pdTRUE) {
        ESP_LOGW(kTag, "Event queue full");
    }
}

void report(esp_err_t err, const char *what)
{
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "%s: %s", what, esp_err_to_name(err));
    }
}

void apply_ip(const IpConfig &ip)
{
    if (ip != IpConfig{} && !ip.complete()) {
        ESP_LOGW(kTag, "Using DHCP: a static address needs ip, netmask, gateway and dns");
    }
    report(radio::set_station_ip(ip.complete() ? std::optional(ip) : std::nullopt),
           "Could not set the station address");
}

void network_task(void *)
{
    Policy policy;
    Settings settings = load();
    bool ap_on = false, station_on = false, ap_dirty = true;
    policy.configure(settings.mode, !settings.ssid.empty(), true, now_ms());

    while (true) {
        Message message;
        if (xQueueReceive(g_queue, &message, pdMS_TO_TICKS(kTickMs)) == pdTRUE) {
            if (message == Message::Connected) {
                /* No address means this was queued before we changed networks. */
                const std::string ip = radio::station_address();
                if (!ip.empty()) {
                    ESP_LOGI(kTag, "Connected to \"%s\", address %s", settings.ssid.c_str(),
                             ip.c_str());
                    policy.connected();
                }
            } else if (message == Message::Disconnected) {
                policy.disconnected(now_ms());
            } else {
                /* Let the web reply get out before the link drops. */
                vTaskDelay(pdMS_TO_TICKS(2000));
                const Settings next = load();
                /* A partly filled in static address leaves DHCP in use. */
                const bool ip_changed = next.ip != settings.ip &&
                                        (next.ip.complete() || settings.ip.complete());
                const bool network_changed = next.ssid != settings.ssid ||
                                             next.password != settings.password || ip_changed;
                ap_dirty |= next.ap_password != settings.ap_password;
                settings = next;
                if (network_changed) {
                    radio::disconnect();
                }
                policy.configure(settings.mode, !settings.ssid.empty(), network_changed, now_ms());
            }
        }

        const Actions actions =
            policy.update(now_ms(), ap_on && radio::ap_has_clients());
        if (actions.disconnect) {
            ESP_LOGW(kTag, "Could not connect to \"%s\"", settings.ssid.c_str());
            radio::disconnect();
        }
        if (actions.ap != ap_on || policy.station_enabled() != station_on) {
            ap_dirty |= actions.ap && !ap_on;
            ap_on = actions.ap;
            station_on = policy.station_enabled();
            report(radio::set_mode(ap_on, station_on), "Could not change Wi-Fi mode");
            captive_dns_set_active(ap_on);
            ESP_LOGI(kTag, "Access point %s", ap_on ? "on" : "off");
        }
        if (ap_on && ap_dirty) {
            const std::string name = status().ap_ssid;
            report(radio::configure_ap(name, settings.ap_password, kApChannel),
                   "Could not configure the access point");
            ap_dirty = false;
        }
        if (actions.connect) {
            apply_ip(settings.ip);
            if (radio::connect(settings.ssid, settings.password) != ESP_OK) {
                policy.disconnected(now_ms());  /* try again shortly */
            }
        }
    }
}

}  // namespace

Status status()
{
    Status result;
    {
        std::scoped_lock lock(g_status_mutex);
        result = g_status;
    }

    const radio::Status current = radio::status();
    result.ap_on = current.ap_enabled;
    result.ip = radio::station_address();
    return result;
}

uint32_t ap_address()
{
    return radio::ap_address();
}

esp_err_t start()
{
    g_queue = xQueueCreate(8, sizeof(Message));
    if (!g_queue) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = add_settings([] { post(Message::SettingsChanged); });
    if (err == ESP_OK) {
        err = esp_netif_init();
    }
    if (err == ESP_OK) {
        err = esp_event_loop_create_default();
    }
    if (err != ESP_OK) {
        return err;
    }

    /* The end of the MAC address tells units apart. */
    const auto mac = radio::ap_mac();
    char name[16];
    std::snprintf(name, sizeof(name), "OHR100-%02X%02X%02X", mac[3], mac[4], mac[5]);
    g_status.ap_ssid = name;

    err = radio::init(
        [](radio::Event event) {
            post(event == radio::Event::Connected ? Message::Connected : Message::Disconnected);
        },
        name);
    if (err == ESP_OK) {
        err = captive_dns_start(radio::ap_address());
    }
    if (err == ESP_OK &&
        xTaskCreate(network_task, "network", 4096, nullptr, 5, nullptr) != pdPASS) {
        err = ESP_ERR_NO_MEM;
    }
    return err;
}

}  // namespace net
