# Lawnbreak module for the ESP32-S3 (Seeed XIAO ESP32S3 on the module kit, hardware/module-kit).
#   . ~/esp/esp-idf-v6.1.1/export.sh
#   idf.py build                 (from this folder)
#   idf.py -p /dev/cu.usbmodem* flash monitor     ON THE BENCH ONLY: never with the board plugged into the controller
cmake_minimum_required(VERSION 3.16)
# The module's firmware version: shown on the page and in the app, and checked by updates over Wi-Fi.
# Bump MODULE_VERSION for every release (modules only offer a higher number); the commit is added so every build can be told apart.
set(MODULE_VERSION "0.1.2")
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
                OUTPUT_VARIABLE GIT_SHA OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
set(PROJECT_VER "${MODULE_VERSION}+${GIT_SHA}")
# re-read the commit after every commit or checkout (git appends to logs/HEAD), not only when CMake first configures:
# the app offers its bundled firmware to modules whose version differs
execute_process(COMMAND git rev-parse --git-path logs/HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
                OUTPUT_VARIABLE GIT_LOG OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(GIT_LOG)
  get_filename_component(GIT_LOG "${GIT_LOG}" ABSOLUTE BASE_DIR ${CMAKE_CURRENT_LIST_DIR})
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${GIT_LOG}")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(lawnbreak)
