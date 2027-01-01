/*
 * A simulated radio for tests in QEMU, built instead of radio_wifi.cpp when
 * CONFIG_NET_FAKE_RADIO is set. All traffic goes over emulated Ethernet, and
 * every request counts as arriving through the access point.
 *
 * The network name chooses what happens when joining:
 *   "test-ok..."    connects
 *   "test-drop..."  connects once, loses the link, then fails
 *   anything else   fails
 *
 * Lines starting "FAKE_RADIO" report calls so that tests can check them.
 */
#include "radio.hpp"
#include "config_store.hpp"

#include <atomic>
#include <cstdio>
#include <mutex>

#include "esp_eth.h"
#include "esp_eth_mac_openeth.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"

namespace net::radio {
namespace {

constexpr int kAssociateMs = 1000;
constexpr int kDropMs = 4000;
constexpr const char *kJoinedAddress = "192.168.1.50";
constexpr const char *kDhcpDns = "192.168.1.1";
constexpr int kDhcpPrefix = 24;

enum class Outcome { Fail, Connect, Drop };

EventHandler g_handler;
esp_netif_t *g_netif;
TimerHandle_t g_timer;
std::atomic<Outcome> g_outcome;
std::atomic<bool> g_connected;
std::optional<IpConfig> g_static_ip;    /* guarded by g_status_mutex */
std::string g_dropped;      /* the "test-drop" name already used up */
std::mutex g_status_mutex;
bool g_ap_enabled;
bool g_station_enabled;

void on_timer(TimerHandle_t)
{
    if (g_connected) {                  /* the "test-drop" link going away */
        g_connected = false;
        g_handler(Event::Disconnected);
    } else if (g_outcome == Outcome::Fail) {
        g_handler(Event::Disconnected);
    } else {
        g_connected = true;
        g_handler(Event::Connected);
        if (g_outcome == Outcome::Drop) {
            xTimerChangePeriod(g_timer, pdMS_TO_TICKS(kDropMs), 0);
        }
    }
}

}  // namespace

esp_err_t init(EventHandler handler, const char *hostname)
{
    g_handler = handler;
    g_timer = xTimerCreate("fake_radio", pdMS_TO_TICKS(kAssociateMs), pdFALSE, nullptr, on_timer);

    esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_ETH();
    g_netif = esp_netif_new(&netif_config);
    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.reset_gpio_num = -1;
    phy_config.autonego_timeout_ms = 100;
    esp_eth_config_t eth_config = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac_config),
                                                     esp_eth_phy_new_generic(&phy_config));
    esp_eth_handle_t eth = nullptr;
    esp_err_t err = esp_eth_driver_install(&eth_config, &eth);
    if (err == ESP_OK) {
        err = esp_netif_attach(g_netif, esp_eth_new_netif_glue(eth));
    }
    if (err == ESP_OK) {
        err = esp_eth_start(eth);
    }
    /* Wait for QEMU's DHCP server, as the address is needed straight away. */
    for (int i = 0; err == ESP_OK && ap_address() == 0; i++) {
        if (i == 100) {
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    printf("FAKE_RADIO init hostname=%s\n", hostname);
    return err;
}

std::array<uint8_t, 6> ap_mac()
{
    std::array<uint8_t, 6> mac{};
    ESP_ERROR_CHECK(esp_read_mac(mac.data(), ESP_MAC_WIFI_SOFTAP));
    return mac;
}

esp_err_t set_mode(bool ap, bool station)
{
    printf("FAKE_RADIO mode ap=%d station=%d\n", ap, station);
    {
        std::scoped_lock lock(g_status_mutex);
        g_ap_enabled = ap;
        g_station_enabled = station;
    }
    if (!station) {
        disconnect();
    }
    return ESP_OK;
}

esp_err_t configure_ap(const std::string &ssid, const std::string &password, int channel)
{
    printf("FAKE_RADIO ap ssid=\"%s\" password=\"%s\" channel=%d\n",
           ssid.c_str(), password.c_str(), channel);
    return ESP_OK;
}

esp_err_t set_station_ip(const std::optional<IpConfig> &config)
{
    if (config) {
        printf("FAKE_RADIO static ip=%s prefix=%u gateway=%s dns=%s\n",
               cfg::ip4_text({config->ip}).c_str(), static_cast<unsigned>(config->prefix),
               cfg::ip4_text({config->gateway}).c_str(), cfg::ip4_text({config->dns}).c_str());
    } else {
        printf("FAKE_RADIO dhcp\n");
    }
    std::scoped_lock lock(g_status_mutex);
    g_static_ip = config;
    return ESP_OK;
}

esp_err_t connect(const std::string &ssid, const std::string &password)
{
    printf("FAKE_RADIO connect ssid=\"%s\" password=\"%s\"\n", ssid.c_str(), password.c_str());
    Outcome outcome = Outcome::Fail;
    if (ssid.starts_with("test-ok")) {
        outcome = Outcome::Connect;
    } else if (ssid.starts_with("test-drop") && ssid != g_dropped) {
        outcome = Outcome::Drop;
    }
    if (outcome == Outcome::Drop) {
        g_dropped = ssid;
    }
    g_outcome = outcome;
    g_connected = false;
    /* This also starts the timer. */
    return xTimerChangePeriod(g_timer, pdMS_TO_TICKS(kAssociateMs), 0) == pdPASS
        ? ESP_OK : ESP_FAIL;
}

esp_err_t scan_networks(std::vector<std::string> &networks)
{
    printf("FAKE_RADIO scan\n");
    networks = {"neighbour", "test-drop", "test-ok"};     /* sorted, like the real one */
    return ESP_OK;
}

void disconnect()
{
    xTimerStop(g_timer, 0);
    g_connected = false;
}

Status status()
{
    Status result;
    std::scoped_lock lock(g_status_mutex);
    result.ap_enabled = g_ap_enabled;
    result.station_enabled = g_station_enabled;
    result.station_connected = g_connected;
    result.rssi = result.station_connected ? -45 : 0;
    return result;
}

bool ap_has_clients()
{
    return false;
}

uint32_t ap_address()
{
    esp_netif_ip_info_t info = {};
    esp_netif_get_ip_info(g_netif, &info);
    return info.ip.addr;
}

std::string station_address()
{
    std::scoped_lock lock(g_status_mutex);
    if (!g_connected) {
        return "";
    }
    return g_static_ip ? cfg::ip4_text({g_static_ip->ip}) : kJoinedAddress;
}

int station_prefix()
{
    std::scoped_lock lock(g_status_mutex);
    if (!g_connected) {
        return 0;
    }
    return g_static_ip ? g_static_ip->prefix : kDhcpPrefix;
}

std::string dns_address()
{
    std::scoped_lock lock(g_status_mutex);
    return g_static_ip ? cfg::ip4_text({g_static_ip->dns}) : kDhcpDns;
}

}  // namespace net::radio
