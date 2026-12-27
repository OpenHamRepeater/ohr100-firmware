if(CONFIG_NET_FAKE_RADIO)
    set(radio "radio_fake.cpp")
    set(needed_comp "esp_eth")
else()
    set(radio "radio_wifi.cpp")
    set(needed_comp "")
endif()

idf_component_register(
    SRCS "manager.cpp" "settings.cpp" "policy.cpp" "${radio}"
         "captive_dns.cpp" "dns_reply.cpp"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    PRIV_REQUIRES config_store ${needed_comp} esp_event esp_netif esp_wifi esp_timer lwip
)
