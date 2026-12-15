# Platform-independent logic. Must not include any ESP-IDF headers so that it
# can also be built by host_tests/ with the PC compiler.
idf_component_register(SRCS "repeater_core.c"
                       INCLUDE_DIRS "include")
