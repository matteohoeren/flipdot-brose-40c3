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


# ---- display modes ----
# Every folder in modes/ is one display mode, named after the folder.  A
# folder with a Kconfig file is optional and built when its option
# FLIPDOT_MODE_<NAME> is on; one without is always built (the ticker and the
# canvas, which the engine needs).  The built modes end up in mode_table.h,
# which engine/mode.h includes.
# (No CONFIGURE_DEPENDS here: ESP-IDF also reads this file in script mode,
# where it is not allowed.  The folders are watched below instead.)
set(modes_dir ${CMAKE_CURRENT_SOURCE_DIR}/modes)
file(GLOB mode_dirs LIST_DIRECTORIES true ${modes_dir}/*)
set(mode_sources)
set(mode_names)
foreach(dir ${mode_dirs})
    if(IS_DIRECTORY ${dir})
        get_filename_component(mode ${dir} NAME)
        string(TOUPPER ${mode} mode_option)
        if(NOT EXISTS ${dir}/Kconfig OR CONFIG_FLIPDOT_MODE_${mode_option})
            file(GLOB sources ${dir}/*.cpp)
            list(APPEND mode_sources ${sources})
            list(APPEND mode_names ${mode})
        endif()
    endif()
endforeach()
list(SORT mode_names)
set(mode_table "// Generated from the folders in main/modes by main/CMakeLists.txt.  Do not edit.\n#pragma once\n\n")
set(mode_rows "")
foreach(mode ${mode_names})
    string(APPEND mode_table "extern const ModeDef fd_mode_${mode};\n")
    string(APPEND mode_rows "    &fd_mode_${mode},\n")
endforeach()
string(APPEND mode_table "\n// One entry per built mode.  A mode's id is its position plus one.\n"
                        "constexpr const ModeDef* const kModeTable[] = {\n${mode_rows}};\n\n")
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    # a mode coming or going, or a source file being added, re-runs CMake
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${modes_dir} ${mode_dirs})
    set(mode_table_file ${CMAKE_BINARY_DIR}/esp-idf/main/mode_table.h)
    if(EXISTS ${mode_table_file})
        file(READ ${mode_table_file} mode_table_current)
    else()
        set(mode_table_current "")
    endif()
    # only rewritten when a mode comes or goes, so the engine is not rebuilt
    # on every configure
    if(NOT "${mode_table_current}" STREQUAL "${mode_table}")
        file(WRITE ${mode_table_file} "${mode_table}")
    endif()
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
        "gfx/text.cpp"
        "engine/frame.cpp"
        "engine/engine.cpp"
        "engine/mode.cpp"
        "net/shell.cpp"
        "net/http_server.cpp"
        "net/legacy_server.cpp"
        "net/servers.cpp"
        ${mode_sources}
        ${CMAKE_BINARY_DIR}/esp-idf/main/webui_html.c
    INCLUDE_DIRS
        ""
        ${CMAKE_BINARY_DIR}/esp-idf/main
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
