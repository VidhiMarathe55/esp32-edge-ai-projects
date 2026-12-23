cmake_minimum_required(VERSION 3.16)
# Shared components from this repo's common/ folder
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../common/p4eye_board")
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../common/edge_alert")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(p4x_eye_acoustic_sentinel)
