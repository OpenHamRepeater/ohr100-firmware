# Plain C++ with no IDF or FreeRTOS calls, so it can also be tested on a PC.
idf_component_register(
    SRCS
        "parser.cpp"
        "registry.cpp"
    INCLUDE_DIRS "include"
)
