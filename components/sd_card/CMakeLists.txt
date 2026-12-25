idf_component_register(
    SRCS
        "sd_card.cpp"
        "sd_wav.cpp"
        "sd_log.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        fatfs
        sdmmc
        esp_driver_sdmmc
        esp_driver_sdspi
        esp_driver_gpio
        esp_ringbuf
        esp_timer
)
