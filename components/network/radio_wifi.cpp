#include "radio.hpp"

#include <bit>
#include <algorithm>
#include <cstring>
#include <set>

#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"

namespace net::radio {
namespace {

constexpr int kMaxClients = 4;

EventHandler g_handler;
esp_netif_t *g_ap;
esp_netif_t *g_station;
bool g_started;
bool g_static_ip;

void on_event(void *, esp_event_base_t base, int32_t id, void *)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        g_handler(Event::Connected);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        g_handler(Event::Disconnected);
    }
}

esp_netif_ip_info_t ip_info(esp_netif_t *netif)
{
    esp_netif_ip_info_t info = {};
    esp_netif_get_ip_info(netif, &info);
    return info;
}

}  // namespace

esp_err_t init(EventHandler handler, const char *hostname)
{
    g_handler = handler;
    g_ap = esp_netif_create_default_wifi_ap();      /* 192.168.4.1, with DHCP */
    g_station = esp_netif_create_default_wifi_sta();
    /* So the router's client list shows which device this is. */
    esp_netif_set_hostname(g_station, hostname);

    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&config);
    if (err == ESP_OK) {
        /* config_store is the only saved copy of the settings. */
        err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    }
    if (err == ESP_OK) {
        err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr);
    }
    if (err == ESP_OK) {
        err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr);
    }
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
    if (!ap && !station) {
        const esp_err_t err = g_started ? esp_wifi_stop() : ESP_OK;
        g_started = false;
        return err;
    }
    esp_err_t err = esp_wifi_set_mode(ap && station ? WIFI_MODE_APSTA :
                                      ap ? WIFI_MODE_AP : WIFI_MODE_STA);
    if (err == ESP_OK && !g_started) {
        err = esp_wifi_start();
        g_started = err == ESP_OK;
    }
    return err;
}

esp_err_t configure_ap(const std::string &ssid, const std::string &password, int channel)
{
    wifi_config_t config = {};
    config.ap.channel = channel;
    config.ap.max_connection = kMaxClients;
    config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    /* The settings limit the lengths to fit these fields. */
    config.ap.ssid_len = ssid.size();
    std::memcpy(config.ap.ssid, ssid.data(), ssid.size());
    std::memcpy(config.ap.password, password.data(), password.size());
    return esp_wifi_set_config(WIFI_IF_AP, &config);
}

esp_err_t set_station_ip(const std::optional<IpConfig> &config)
{
    if (!config) {
        if (!g_static_ip) {
            return ESP_OK;
        }
        /* This also clears the static address and DNS server. */
        const esp_err_t err = esp_netif_dhcpc_start(g_station);
        g_static_ip = err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED;
        return g_static_ip ? err : ESP_OK;
    }

    esp_netif_ip_info_t info = {};
    esp_netif_dns_info_t dns = {};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    info.ip = config->ip;
    info.netmask.addr = esp_netif_htonl(0xffffffffu << (32 - config->prefix));
    info.gw = config->gateway;
    dns.ip.u_addr.ip4 = config->dns;
    esp_err_t err = esp_netif_dhcpc_stop(g_station);
    if (err == ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
        err = ESP_OK;
    }
    if (err == ESP_OK) {
        g_static_ip = true;
        err = esp_netif_set_ip_info(g_station, &info);
    }
    if (err == ESP_OK) {
        err = esp_netif_set_dns_info(g_station, ESP_NETIF_DNS_MAIN, &dns);
    }
    return err;
}

esp_err_t connect(const std::string &ssid, const std::string &password)
{
    wifi_config_t config = {};
    std::memcpy(config.sta.ssid, ssid.data(), ssid.size());
    std::memcpy(config.sta.password, password.data(), password.size());
    /* With a password, refuse an open network that borrows the name. */
    config.sta.threshold.authmode = password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    config.sta.pmf_cfg.capable = true;
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;     /* pick the strongest */
    const esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
    return err == ESP_OK ? esp_wifi_connect() : err;
}

esp_err_t scan_networks(std::vector<std::string> &networks)
{
    networks.clear();
    wifi_mode_t original_mode;
    esp_err_t err = esp_wifi_get_mode(&original_mode);
    if (err != ESP_OK) {
        return err;
    }

    /* An AP-only captive portal needs STA enabled to perform a scan. */
    const bool restore_ap_only = original_mode == WIFI_MODE_AP;
    if (restore_ap_only) {
        err = esp_wifi_set_mode(WIFI_MODE_APSTA);
        if (err != ESP_OK) {
            return err;
        }
    }

    wifi_scan_config_t config = {};
    config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    config.show_hidden = false;
    err = esp_wifi_scan_start(&config, true);
    if (err == ESP_OK) {
        uint16_t count = 0;
        err = esp_wifi_scan_get_ap_num(&count);
        if (err == ESP_OK && count > 0) {
            std::vector<wifi_ap_record_t> records(count);
            err = esp_wifi_scan_get_ap_records(&count, records.data());
            if (err == ESP_OK) {
                std::set<std::string> unique;
                for (uint16_t i = 0; i < count; ++i) {
                    const size_t length = strnlen(
                        reinterpret_cast<const char *>(records[i].ssid),
                        sizeof(records[i].ssid));
                    if (length > 0) {
                        unique.emplace(reinterpret_cast<const char *>(records[i].ssid), length);
                    }
                }
                networks.assign(unique.begin(), unique.end());
            }
        }
    }

    if (restore_ap_only) {
        const esp_err_t restore_err = esp_wifi_set_mode(WIFI_MODE_AP);
        if (err == ESP_OK) {
            err = restore_err;
        }
    }
    return err;
}

void disconnect()
{
    if (g_started) {
        esp_wifi_disconnect();
    }
}

bool ap_has_clients()
{
    wifi_sta_list_t list = {};
    return esp_wifi_ap_get_sta_list(&list) == ESP_OK && list.num > 0;
}

uint32_t ap_address()
{
    return ip_info(g_ap).ip.addr;
}

std::string station_address()
{
    const esp_netif_ip_info_t info = ip_info(g_station);
    if (info.ip.addr == 0 || !esp_netif_is_netif_up(g_station)) {
        return {};
    }
    char text[16];
    return esp_ip4addr_ntoa(&info.ip, text, sizeof(text));
}

int station_prefix()
{
    return std::popcount(ip_info(g_station).netmask.addr);
}

std::string dns_address()
{
    esp_netif_dns_info_t dns = {};
    if (esp_netif_get_dns_info(g_station, ESP_NETIF_DNS_MAIN, &dns) != ESP_OK ||
        dns.ip.type != ESP_IPADDR_TYPE_V4 || dns.ip.u_addr.ip4.addr == 0) {
        return {};
    }
    char text[16];
    return esp_ip4addr_ntoa(&dns.ip.u_addr.ip4, text, sizeof(text));
}

Status status()
{
    Status result;
    wifi_mode_t mode = WIFI_MODE_NULL;
    if (esp_wifi_get_mode(&mode) == ESP_OK) {
        result.ap_enabled = mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA;
        result.station_enabled = mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA;
    }

    /* This API logs a warning when the station is not associated. An address
     * is only present after the station has obtained an IP, so avoid calling
     * it while disconnected (and only run this query when status is requested). */
    if (!station_address().empty()) {
        wifi_ap_record_t connected = {};
        if (esp_wifi_sta_get_ap_info(&connected) == ESP_OK) {
            result.station_connected = true;
            result.rssi = connected.rssi;
        }
    }
    return result;
}

}  // namespace net::radio
