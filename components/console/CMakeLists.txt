# console_session.cpp is plain C++, so it can be tested on a PC.
idf_component_register(
    SRCS
        "config_cli.cpp"
        "console_session.cpp"
        "telnet_server.cpp"
        "uart_console.cpp"
        "uart_settings.cpp"
    INCLUDE_DIRS "include"
    REQUIRES command_nexus
    PRIV_REQUIRES
        config_store
        esp_app_format
        esp_driver_uart
        storage
        lwip
)
