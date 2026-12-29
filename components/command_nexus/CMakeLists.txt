# The .cpp files are plain C++ so they can be tested on a PC. FreeRTOS use is
# confined to freertos_lock.*.
idf_component_register(
    SRCS
        "builtin_commands.cpp"
        "freertos_lock.cpp"
        "nexus.cpp"
        "parser.cpp"
        "registry.cpp"
    INCLUDE_DIRS "include"
)
