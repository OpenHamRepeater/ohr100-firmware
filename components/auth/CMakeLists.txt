# Plain C++ that can be tested on a PC, except auth_device.cpp.
idf_component_register(
    SRCS
        "auth_commands.cpp"
        "auth_device.cpp"
        "auth_format.cpp"
        "auth.cpp"
    INCLUDE_DIRS "include"
    REQUIRES command_nexus
    PRIV_REQUIRES
        config_store
        esp_timer
        mbedtls
)
