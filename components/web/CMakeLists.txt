idf_component_register(
    SRCS
        "server.cpp"
        "api.cpp"
        "auth_check.cpp"
    INCLUDE_DIRS "include"
    REQUIRES
        auth
        command_nexus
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
)

# Files served by the web server. With CONFIG_WEB_MINIFY, each is minified into
# the build directory and that copy is embedded. The files in www/ are left as
# they are.
set(web_files
    app.js
    index.html
    login.html
    portal.html
    settings.html
    style.css
    wifi.html
)

idf_build_get_property(python PYTHON)
foreach(file IN LISTS web_files)
    set(source "${COMPONENT_DIR}/www/${file}")
    if(NOT CONFIG_WEB_MINIFY)
        target_add_binary_data(${COMPONENT_LIB} "${source}" BINARY)
        continue()
    endif()

    set(minified "${CMAKE_CURRENT_BINARY_DIR}/www/${file}")
    add_custom_command(
        OUTPUT "${minified}"
        COMMAND ${python} "${COMPONENT_DIR}/minify.py" "${source}" "${minified}"
        DEPENDS "${source}" "${COMPONENT_DIR}/minify.py"
        VERBATIM
    )
    string(MAKE_C_IDENTIFIER "${file}" name)
    add_custom_target(web_minify_${name} DEPENDS "${minified}")
    target_add_binary_data(${COMPONENT_LIB} "${minified}" BINARY
                           DEPENDS web_minify_${name})
endforeach()
