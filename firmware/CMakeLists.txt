# NexusAid hub firmware, ESP-IDF 6.1.1 project (D1).
#   idf.py set-target esp32s3 && idf.py build
# PlatformIO uses this same file (platformio.ini, env "hub").
cmake_minimum_required(VERSION 3.22)

# Optional: use local checkouts instead of the component registry
# (-DNEXUS_LOCAL_COMPONENTS=/path/with/lvgl/and/esp_littlefs).
if(DEFINED NEXUS_LOCAL_COMPONENTS)
  list(APPEND EXTRA_COMPONENT_DIRS ${NEXUS_LOCAL_COMPONENTS})
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# LVGL reads our ui/lv_conf.h (one config for the board and the simulator).
idf_build_set_property(COMPILE_OPTIONS "-I${CMAKE_CURRENT_LIST_DIR}/ui" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-DLV_LVGL_H_INCLUDE_SIMPLE" APPEND)
project(nexusaid_hub)
