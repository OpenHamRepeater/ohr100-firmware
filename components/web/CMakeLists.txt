idf_component_register(
    SRCS
        "server.cpp"
        "api.cpp"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    PRIV_REQUIRES
        cjson
        config_store
        esp_app_format
        esp_http_server
        esp_netif
        esp_timer
        lwip
        network
    EMBED_FILES
        "www/app.js"
        "www/index.html"
        "www/portal.html"
        "www/settings.html"
        "www/style.css"
        "www/wifi.html"
)
