# Plain C++, so it can be tested on a PC.
idf_component_register(
    SRCS
        "auth_commands.cpp"
        "auth.cpp"
    INCLUDE_DIRS "include"
    REQUIRES command_nexus
)
