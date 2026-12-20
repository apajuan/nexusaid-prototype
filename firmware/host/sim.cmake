# SDL2 simulator (D3). Builds the real UI and app code against fake hardware.
# LVGL comes from LVGL_DIR if given (a local clone at tag v9.5.0), else it is
# downloaded from GitHub at the same tag.
# With Emscripten (emcmake cmake ...) the same code builds for the browser:
# no SDL2, the page draws the screen (see firmware/web/).
if(NOT EMSCRIPTEN)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED sdl2)
  find_package(ZLIB REQUIRED)
endif()

set(LVGL_DIR "" CACHE PATH "Path to an LVGL v9.5.0 checkout (optional)")
if(LVGL_DIR STREQUAL "")
  include(FetchContent)
  FetchContent_Declare(lvgl GIT_REPOSITORY https://github.com/lvgl/lvgl.git
                       GIT_TAG v9.5.0 GIT_SHALLOW TRUE)
  FetchContent_GetProperties(lvgl)
  if(NOT lvgl_POPULATED)
    FetchContent_Populate(lvgl)
  endif()
  set(LVGL_DIR ${lvgl_SOURCE_DIR})
endif()

file(GLOB_RECURSE LVGL_SRC ${LVGL_DIR}/src/*.c)
add_library(nexus_lvgl STATIC ${LVGL_SRC})
target_include_directories(nexus_lvgl PUBLIC ${LVGL_DIR} ${LVGL_DIR}/.. ${FW}/ui)
target_compile_definitions(nexus_lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE LV_LVGL_H_INCLUDE_SIMPLE)
target_compile_options(nexus_lvgl PRIVATE -w -O2)

file(GLOB UI_SRC ${FW}/ui/*.cpp ${FW}/ui/fonts/*.c)
add_executable(nexus_sim ${FW}/sim/sim_main.cpp ${FW}/hal/runtime.cpp
               ${FW}/hal/sim/sim_hal.cpp ${UI_SRC})
target_include_directories(nexus_sim PRIVATE ${FW}/ui ${FW}/hal/sim ${SDL2_INCLUDE_DIRS})
target_compile_definitions(nexus_sim PRIVATE NEXUSAID_SIM)
target_compile_options(nexus_sim PRIVATE -Wall -Wextra -Wno-unused-parameter
                       $<$<COMPILE_LANGUAGE:C>:-w>)
if(EMSCRIPTEN)
  target_link_libraries(nexus_sim nexus_app nexus_lvgl)
  target_link_options(nexus_sim PRIVATE -sALLOW_MEMORY_GROWTH=1 -sMODULARIZE=1
    -sEXPORT_NAME=NexusSim -sENVIRONMENT=web -sINVOKE_RUN=1
    "-sEXPORTED_FUNCTIONS=['_main','_web_fb','_web_frame','_web_touch','_web_cmd','_web_speed','_web_backlight','_web_status','_web_sounds']"
    "-sEXPORTED_RUNTIME_METHODS=['ccall','cwrap','UTF8ToString','HEAPU8']")
else()
  target_link_libraries(nexus_sim nexus_app nexus_lvgl ${SDL2_LIBRARIES} ZLIB::ZLIB)
endif()
if(NEXUS_SANITIZE)
  target_link_options(nexus_sim PRIVATE -fsanitize=address,undefined)
endif()
