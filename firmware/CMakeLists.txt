# The following lines of boilerplate have to be in this project's CMakeLists
# in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.19)
# webui_html.c is created by a build rule, so it may not exist yet at
# configure time (see main/CMakeLists.txt)
set(CMAKE_POLICY_DEFAULT_CMP0111 NEW)
set(IDF_TARGET esp32)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(flipdot)

# The web UI (../webui) is rebuilt and embedded by main/CMakeLists.txt.
