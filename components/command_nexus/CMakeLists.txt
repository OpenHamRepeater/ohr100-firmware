idf_component_register(
    SRCS
        "command_registry.cpp"
        "command_queue.cpp"
        "command_nexus.cpp"
    INCLUDE_DIRS "include"
    REQUIRES
        freertos
)
