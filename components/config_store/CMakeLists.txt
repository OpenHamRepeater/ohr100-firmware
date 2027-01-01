idf_component_register(
    SRCS
        "config_json.cpp"
        "config_store.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_netif
    PRIV_REQUIRES
        cjson
        nvs_flash
    )
