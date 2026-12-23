cmake_minimum_required(VERSION 3.16)
# Shared alert format and Wi-Fi helper from this repo's common/ folder
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../common/edge_alert")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(tab5_warden_console)
