# cli_commands.cpp, coredump.cpp and log_line.cpp can be tested on a PC.
idf_component_register(
    SRCS
        "cli_commands.cpp"
        "coredump.cpp"
        "log_forward.cpp"
        "log_line.cpp"
    INCLUDE_DIRS "include"
    REQUIRES command_nexus
    PRIV_REQUIRES
        config_store
        esp_partition
        esp_ringbuf
        log
        lwip
        storage
)
