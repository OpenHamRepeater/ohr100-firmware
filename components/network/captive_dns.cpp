#include "captive_dns.hpp"

#include <array>
#include <atomic>
#include <cstring>

#include "dns_reply.hpp"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

namespace net {
namespace {

std::atomic<bool> g_active;
uint32_t g_address;
int g_socket = -1;

void dns_task(void *)
{
    std::array<uint8_t, 512> query, reply;
    std::array<uint8_t, 4> address;
    std::memcpy(address.data(), &g_address, address.size());

    while (true) {
        sockaddr_in from = {};
        socklen_t from_len = sizeof(from);
        const int n = recvfrom(g_socket, query.data(), query.size(), 0,
                               reinterpret_cast<sockaddr *>(&from), &from_len);
        if (n <= 0) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        /* Never answer the joined network: compare the /24 with the AP's. */
        if (!g_active || std::memcmp(&from.sin_addr.s_addr, address.data(), 3) != 0) {
            continue;
        }
        const size_t len = dns_reply({query.data(), static_cast<size_t>(n)}, reply, address);
        if (len) {
            sendto(g_socket, reply.data(), len, 0,
                   reinterpret_cast<sockaddr *>(&from), from_len);
        }
    }
}

}  // namespace

esp_err_t captive_dns_start(uint32_t ap_address)
{
    g_address = ap_address;
    g_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in local = {};
    local.sin_family = AF_INET;
    local.sin_port = htons(53);
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    if (g_socket < 0 ||
        bind(g_socket, reinterpret_cast<sockaddr *>(&local), sizeof(local)) != 0 ||
        xTaskCreate(dns_task, "captive_dns", 4096, nullptr, 3, nullptr) != pdPASS) {
        ESP_LOGE("captive_dns", "Could not start");
        return ESP_FAIL;
    }
    return ESP_OK;
}

void captive_dns_set_active(bool active)
{
    g_active = active;
}

}  // namespace net
