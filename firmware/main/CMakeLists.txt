# The web UI in ../webui is built by vite into a single index.html, which is
# then embedded as a gzipped C array.  Set FLIPDOT_BUILD_WEBUI=OFF to embed
# webui/dist/index.html as it is.
set(webui_dir ${CMAKE_CURRENT_SOURCE_DIR}/../../webui)
set(webui_html ${webui_dir}/dist/index.html)

option(FLIPDOT_BUILD_WEBUI "Build the web UI with pnpm whenever its sources change" ON)
# ESP-IDF also reads this file in script mode to collect the requirements,
# where build rules are not allowed.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    if(FLIPDOT_BUILD_WEBUI AND EXISTS ${webui_dir}/package.json)
        file(GLOB_RECURSE webui_sources CONFIGURE_DEPENDS
             ${webui_dir}/src/* ${webui_dir}/public/* ${webui_dir}/index.html
             ${webui_dir}/vite.config.ts ${webui_dir}/package.json ${webui_dir}/pnpm-lock.yaml)
        set(webui_commands
            COMMAND pnpm install --frozen-lockfile --prefer-offline
            COMMAND pnpm build)
        set(webui_depends ${webui_sources})
    elseif(NOT EXISTS ${webui_html})
        message(FATAL_ERROR "webui/dist/index.html is missing: run `pnpm build` in webui/ or enable FLIPDOT_BUILD_WEBUI")
    endif()

    add_custom_command(
        OUTPUT ${CMAKE_BINARY_DIR}/esp-idf/main/webui_html.c
        ${webui_commands}
        COMMAND ${PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/embed.py
                ${webui_html} ${CMAKE_BINARY_DIR}/esp-idf/main/webui_html.c
        DEPENDS ${webui_depends}
        WORKING_DIRECTORY ${webui_dir}
        COMMENT "Building and embedding web UI"
        VERBATIM)
endif()



idf_component_register(
    SRCS
        "main.cpp"
        "commandinterpreter.cpp"
        "settings.cpp"
        "leds.cpp"
        "buffers/ws2812buffer.cpp"
        "controllers/flipdotdisplay.cpp"
        "controllers/ws2812controller.cpp"
        "drivers/flipdotdriver.cpp"
        "drivers/ws2812driver.cpp"
        "libs/wifi.cpp"
        "libs/nvs.cpp"
        "util/bitarray.cpp"
        "util/pixelmap.cpp"
        "libs/clock.cpp"
        "chain/chain.cpp"
        "data/json_stream.cpp"
        "data/schedule_parse.cpp"
        "data/schedule.cpp"
        "gfx/text.cpp"
        "engine/frame.cpp"
        "engine/engine.cpp"
        "engine/ticker.cpp"
        "engine/canvas.cpp"
        "engine/life.cpp"
        "engine/pong.cpp"
        "engine/schedule.cpp"
        "engine/clock.cpp"
        "net/shell.cpp"
        "net/http_server.cpp"
        "net/legacy_server.cpp"
        "net/servers.cpp"
        ${CMAKE_BINARY_DIR}/esp-idf/main/webui_html.c
    INCLUDE_DIRS
        ""
    REQUIRES
        ringbuffer
        esp_http_server
        esp_http_client
        mbedtls
        nvs_flash
        mdns
        json
        esp_timer
        driver
        esp_netif
        esp_event
        esp_wifi
        lwip
)
