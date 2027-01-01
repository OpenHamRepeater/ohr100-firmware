if(CONFIG_NET_FAKE_RADIO)
    set(radio "radio_fake.cpp")
else()
    set(radio "radio_wifi.cpp")
endif()

idf_component_register(
    SRCS
        "${radio}"
        "captive_dns.cpp"
        "cli_commands.cpp"
        "dns_reply.cpp"
        "manager.cpp"
        "policy.cpp"
        "settings.cpp"
    INCLUDE_DIRS "include"
    REQUIRES command_nexus
    PRIV_INCLUDE_DIRS "."
    PRIV_REQUIRES
        config_store
        esp_eth
        esp_event
        esp_netif
        esp_timer
        esp_wifi
        lwip
        timekeeping
)
