# ESP-IDF specific glue: network, storage, OTA, web, MQTT.
idf_component_register(SRCS "platform.c"
                       INCLUDE_DIRS "include")
