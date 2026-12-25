/* Brings up the network and reapplies it when the settings change. */
#include "wifi_ap.hpp"

#include <cstring>
#include <string>

#include "sdkconfig.h"
#include "config_store.hpp"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi_settings.hpp"
#if CONFIG_OHR_QEMU_ETH
#include "esp_eth.h"
#include "esp_eth_mac_openeth.h"
#else
#include "esp_wifi.h"
#endif

namespace wifi {
namespace {

constexpr int kMaxConnections = 4;
constexpr const char *kTag = "wifi_ap";
TaskHandle_t g_apply_task;

esp_err_t apply_settings()
{
    const cfg::Store &config = cfg::store();
    const std::string ssid = config.get<std::string>(kSsid).value();
    const std::string password = config.get<std::string>(kPassword).value();
    const int channel = config.get<int32_t>(kChannel).value();

#if CONFIG_OHR_QEMU_ETH
    ESP_LOGI(kTag, "QEMU: would use SSID \"%s\" on channel %d", ssid.c_str(), channel);
    return ESP_OK;
#else
    wifi_config_t ap_cfg = {};
    ap_cfg.ap.channel = channel;
    ap_cfg.ap.max_connection = kMaxConnections;
    ap_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    /* Both driver fields may be completely full, with no terminating null.
     * The settings limit their lengths to fit. */
    ap_cfg.ap.ssid_len = ssid.size();
    std::memcpy(ap_cfg.ap.ssid, ssid.data(), ssid.size());
    std::memcpy(ap_cfg.ap.password, password.data(), password.size());

    esp_err_t err = esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "Could not configure AP: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(kTag, "AP \"%s\" on channel %d", ssid.c_str(), channel);
    }
    return err;
#endif
}

void apply_task(void *)
{
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        /* Let a web or serial reply get out before the link drops. */
        vTaskDelay(pdMS_TO_TICKS(2000));
        apply_settings();
    }
}

void on_settings_changed()
{
    if (g_apply_task) {
        xTaskNotifyGive(g_apply_task);
    }
}

}  // namespace

esp_err_t start_ap()
{
    ESP_ERROR_CHECK(register_settings(on_settings_changed));
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

#if CONFIG_OHR_QEMU_ETH
    /* QEMU has no radio, so use its emulated OpenCores Ethernet instead. */
    esp_netif_config_t netif_cfg = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *netif = esp_netif_new(&netif_cfg);
    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.reset_gpio_num = -1;
    phy_cfg.autonego_timeout_ms = 100;
    esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac_cfg),
                                                  esp_eth_phy_new_generic(&phy_cfg));
    esp_eth_handle_t eth = nullptr;
    ESP_ERROR_CHECK(esp_eth_driver_install(&eth_cfg, &eth));
    ESP_ERROR_CHECK(esp_netif_attach(netif, esp_eth_new_netif_glue(eth)));
    ESP_ERROR_CHECK(apply_settings());
    ESP_ERROR_CHECK(esp_eth_start(eth));
#else
    /* Default AP netif: 192.168.4.1 with a DHCP server. */
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));
    /* config_store is the only saved copy of the settings. */
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(apply_settings());
    ESP_ERROR_CHECK(esp_wifi_start());
#endif

    if (xTaskCreate(apply_task, "wifi_apply", 4096, nullptr, 5, &g_apply_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

}  // namespace wifi
