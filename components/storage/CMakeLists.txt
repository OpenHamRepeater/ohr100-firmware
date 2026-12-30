idf_component_register(
    SRCS
        "storage.cpp"
        "storage_cli.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        esp_driver_gpio
        esp_driver_spi
        fatfs
        nvs_flash
        sdmmc
        command_nexus
)
