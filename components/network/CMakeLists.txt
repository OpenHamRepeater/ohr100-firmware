idf_component_register(
    SRCS "manager.cpp" "settings.cpp" "policy.cpp" "radio_wifi.cpp"
         "captive_dns.cpp" "dns_reply.cpp"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    PRIV_REQUIRES config_store esp_event esp_netif esp_wifi esp_timer lwip
)
