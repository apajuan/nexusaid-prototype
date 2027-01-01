# PC build: unit tests (D2) and the SDL2 simulator (D3).
#   cmake -S firmware/host -B build/host && cmake --build build/host -j
#   ./build/host/nexus_tests
cmake_minimum_required(VERSION 3.16)
project(nexusaid_host CXX C)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()
option(NEXUS_SANITIZE "Build tests with address and undefined-behaviour sanitizers" ON)
option(NEXUS_BUILD_SIM "Build the SDL2 simulator" ON)

set(FW ${CMAKE_CURRENT_SOURCE_DIR}/..)
file(GLOB APP_SRC ${FW}/app/*.cpp)
add_library(nexus_app STATIC ${APP_SRC} ${FW}/hal/common/posix_fs.cpp)
target_include_directories(nexus_app PUBLIC ${FW}/app ${FW}/hal ${FW}/hal/common)
target_compile_options(nexus_app PRIVATE -Wall -Wextra -Wno-unused-parameter)

file(GLOB TEST_SRC ${FW}/test/*.cpp)
add_executable(nexus_tests ${TEST_SRC})
target_include_directories(nexus_tests PRIVATE ${FW}/test ${FW}/test/vendor)
target_link_libraries(nexus_tests nexus_app)
if(NEXUS_SANITIZE)
  target_compile_options(nexus_app PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_compile_options(nexus_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(nexus_tests PRIVATE -fsanitize=address,undefined)
endif()
enable_testing()
add_test(NAME unit COMMAND nexus_tests)

if(NEXUS_BUILD_SIM)
  include(${CMAKE_CURRENT_SOURCE_DIR}/sim.cmake OPTIONAL)
endif()
