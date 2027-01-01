/*
 * Network connections: a Wi-Fi client, and a fallback access point with a
 * captive portal. Ethernet will be added here as another way to be connected.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "command_registry.hpp"
#include "esp_err.h"

namespace net {

/* Full config names. */
inline constexpr const char *kSsid = "wifi.ssid";                /* network to join */
inline constexpr const char *kPassword = "wifi.password";        /* empty if open */
inline constexpr const char *kApPassword = "wifi.ap_password";
inline constexpr const char *kApMode = "wifi.ap_mode";
/* Static addressing for the station. Used instead of DHCP when all are set. */
inline constexpr const char *kIp = "wifi.ip";
inline constexpr const char *kNetmask = "wifi.netmask";
inline constexpr const char *kGateway = "wifi.gateway";
inline constexpr const char *kDns = "wifi.dns";
inline constexpr const char *kNtpServer = "time.ntp_server";     /* empty for none */

/* Access point channel. It follows the joined network when both are on. */
inline constexpr int kApChannel = 6;

inline constexpr size_t kSsidMaxLength = 32;
inline constexpr size_t kPasswordMinLength = 8;
inline constexpr size_t kPasswordMaxLength = 63;
inline constexpr size_t kHexKeyLength = 64;     /* a raw WPA key */

/* Values of wifi.ap_mode. */
enum class ApMode : int32_t {
    Never = 0,          /* no access point */
    Always = 1,         /* access point only; never joins a network */
    FallbackTimed = 2,  /* on while not connected, for up to 30 minutes */
    Fallback = 3,       /* on while not connected */
};

/* The station's static addresses, as dotted decimal. */
struct IpConfig {
    std::string ip, netmask, gateway, dns;

    bool complete() const
    {
        return !ip.empty() && !netmask.empty() && !gateway.empty() && !dns.empty();
    }
    bool operator==(const IpConfig &) const = default;
};

struct Status {
    std::string ap_ssid;    /* "OHR100-xxxxxx" */
    bool ap_on = false;
    std::string ip;         /* address on the joined network, empty if none */
};

/* Add the settings and start networking. Call after nvs_flash_init(). */
esp_err_t start();

/* Register the Wi-Fi, network and time CLI-mode commands before text interfaces start. */
bool register_cli_commands(nexus::CommandRegistry &registry);
Status status();

/* The access point's IPv4 address, in network byte order. */
uint32_t ap_address();

}  // namespace net
