# Two apps from one project (R2.1, R2.4):
#   hub (default)          ESP32-S3 board, everything in firmware/
#   fake_meter             any spare ESP32, sources in ../fake-meter/
#   touch_test             screen and touch check for the 7" board, touch_test/
# Pick with -DNEXUS_APP=fake_meter (PlatformIO env "fake_meter" does this).
set(FW ${CMAKE_CURRENT_LIST_DIR}/..)
idf_build_get_property(nx_app NEXUS_APP)
if(nx_app STREQUAL "fake_meter")
  idf_component_register(
    SRCS ${FW}/../fake-meter/fake_meter.cpp ${FW}/app/glucose.cpp ${FW}/app/timeutil.cpp
    INCLUDE_DIRS ${FW}/app
    REQUIRES bt nvs_flash esp_driver_uart esp_timer)
elseif(nx_app STREQUAL "touch_test")
  idf_component_register(
    SRCS ${FW}/touch_test/touch_test.cpp
    INCLUDE_DIRS ${FW}/hal
    REQUIRES esp_lcd esp_driver_i2c esp_driver_gpio esp_timer esp_psram)
else()
  file(GLOB APP_SRC ${FW}/app/*.cpp)
  file(GLOB ESP_SRC ${FW}/hal/esp/*.cpp)
  file(GLOB UI_SRC ${FW}/ui/*.cpp ${FW}/ui/fonts/*.c)
  idf_component_register(
    SRCS main.cpp ${APP_SRC} ${ESP_SRC} ${UI_SRC} ${FW}/hal/runtime.cpp ${FW}/hal/common/posix_fs.cpp
    INCLUDE_DIRS . ${FW}/app ${FW}/hal ${FW}/hal/common ${FW}/hal/esp ${FW}/ui
    REQUIRES lvgl littlefs bt nvs_flash fatfs sdmmc esp_driver_sdmmc esp_driver_sdspi esp_driver_i2c
             esp_driver_ledc esp_driver_gpio esp_driver_spi esp_driver_uart esp_driver_usb_serial_jtag esp_lcd esp_timer esp_psram)
endif()
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
