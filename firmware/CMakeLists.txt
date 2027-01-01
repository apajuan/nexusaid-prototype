# NexusAid hub firmware, ESP-IDF 6.1.1 project (D1).
#   idf.py set-target esp32s3 && idf.py build
# PlatformIO uses this same file (platformio.ini, env "hub").
cmake_minimum_required(VERSION 3.22)

# Optional: use local checkouts instead of the component registry
# (-DNEXUS_LOCAL_COMPONENTS=/path/with/lvgl/and/esp_littlefs).
if(DEFINED NEXUS_LOCAL_COMPONENTS)
  list(APPEND EXTRA_COMPONENT_DIRS ${NEXUS_LOCAL_COMPONENTS})
endif()

# The fake meter has its own settings (plain ESP32, 4 MB flash, NimBLE peripheral).
if(NEXUS_APP STREQUAL "fake_meter")
  set(SDKCONFIG_DEFAULTS ${CMAKE_CURRENT_LIST_DIR}/../fake-meter/sdkconfig.defaults)
  set(COMPONENTS main)  # only what main needs: no LVGL, no LittleFS
  # PlatformIO puts its own component (__pio_env) in the IDF folder; keep it.
  if(EXISTS "$ENV{IDF_PATH}/components/__pio_env")
    list(APPEND COMPONENTS __pio_env)
  endif()
endif()

# Touch test: the board's screen and touch only, nothing else.
if(NEXUS_APP STREQUAL "touch_test")
  set(SDKCONFIG_DEFAULTS ${CMAKE_CURRENT_LIST_DIR}/touch_test/sdkconfig.defaults)
  set(COMPONENTS main)  # no LVGL, no LittleFS, no Bluetooth
  if(EXISTS "$ENV{IDF_PATH}/components/__pio_env")
    list(APPEND COMPONENTS __pio_env)
  endif()
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# main/CMakeLists.txt reads this (plain variables are not visible there
# while ESP-IDF works out component requirements).
if(NOT DEFINED NEXUS_APP)
  set(NEXUS_APP hub)
endif()
idf_build_set_property(NEXUS_APP ${NEXUS_APP})
# LVGL reads our ui/lv_conf.h (one config for the board and the simulator).
idf_build_set_property(COMPILE_OPTIONS "-I${CMAKE_CURRENT_LIST_DIR}/ui" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-DLV_LVGL_H_INCLUDE_SIMPLE" APPEND)
if(NEXUS_APP STREQUAL "fake_meter")
  project(nexusaid_fake_meter)
elseif(NEXUS_APP STREQUAL "touch_test")
  project(nexusaid_touch_test)
else()
  project(nexusaid_hub)
endif()
