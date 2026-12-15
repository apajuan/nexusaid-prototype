set(FW ${CMAKE_CURRENT_LIST_DIR}/..)
file(GLOB APP_SRC ${FW}/app/*.cpp)
file(GLOB ESP_SRC ${FW}/hal/esp/*.cpp)
file(GLOB UI_SRC ${FW}/ui/*.cpp ${FW}/ui/fonts/*.c)
idf_component_register(
  SRCS main.cpp ${APP_SRC} ${ESP_SRC} ${UI_SRC} ${FW}/hal/runtime.cpp ${FW}/hal/common/posix_fs.cpp
  INCLUDE_DIRS . ${FW}/app ${FW}/hal ${FW}/hal/common ${FW}/hal/esp ${FW}/ui
  REQUIRES lvgl littlefs bt nvs_flash fatfs sdmmc esp_driver_sdmmc esp_driver_sdspi esp_driver_i2c
           esp_driver_ledc esp_driver_uart esp_driver_usb_serial_jtag esp_lcd esp_timer esp_psram)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
string(TIMESTAMP NX_BUILD "%Y-%m-%d %H:%M" UTC)
target_compile_definitions(${COMPONENT_LIB} PRIVATE NEXUSAID_BUILD_DATE="${NX_BUILD}")
