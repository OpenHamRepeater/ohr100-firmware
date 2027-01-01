/* The hardware side of networking, kept thin. Used only by the manager. */
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "esp_err.h"
#include "network.hpp"

namespace net::radio {

enum class Event { Connected, Disconnected };
using EventHandler = void (*)(Event);

struct Status {
    bool ap_enabled = false;
    bool station_enabled = false;
    bool station_connected = false;
    int rssi = 0;
};

/* Call after esp_netif_init() and creating the default event loop. */
esp_err_t init(EventHandler handler, const char *hostname);
std::array<uint8_t, 6> ap_mac();

esp_err_t set_mode(bool ap, bool station);
esp_err_t configure_ap(const std::string &ssid, const std::string &password, int channel);
/* How the station gets its address: these, or DHCP if empty. Call before connect(). */
esp_err_t set_station_ip(const std::optional<IpConfig> &config);
esp_err_t connect(const std::string &ssid, const std::string &password);
esp_err_t scan_networks(std::vector<std::string> &networks);
void disconnect();

bool ap_has_clients();
uint32_t ap_address();          /* network byte order */
std::string station_address();  /* empty if none */
int station_prefix();           /* netmask length in use, 0 if none */
std::string dns_address();      /* the DNS server in use, empty if none */
Status status();

}  // namespace net::radio
