idf_component_register(
    SRCS
        "cli_commands.cpp"
        "timekeeping.cpp"
    INCLUDE_DIRS "include"
    REQUIRES command_nexus
    PRIV_REQUIRES
        config_store
        esp_event
        esp_netif
        lwip
)
