# Tests on the computer for the plain C++ parts of the server (lib/server_core). The firmware itself is built with PlatformIO (see README.md).
#   cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure
# The core library (esp-sendspin-core) comes from a folder next to this one, from -DESP_SENDSPIN_CORE_DIR=..., or is fetched from GitHub.
cmake_minimum_required(VERSION 3.16)
project(esp_multiroom_server_tests C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra -Wno-unused-parameter)
option(SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer (for the fuzz tests)" OFF)
if(SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined -g)
  add_link_options(-fsanitize=address,undefined)
endif()

set(ESP_SENDSPIN_CORE_DIR "" CACHE PATH "A checkout of esp-sendspin-core")
# the commit with the FLAC encoder and the visualizer role (branch feat/visualizer-server of the core, until the owner tags it); keep it the one platformio.ini has
set(ESP_SENDSPIN_CORE_TAG "5736dc84b8ee64252b1c5e5bcaef03d8cf1b8793" CACHE STRING "The commit, branch or tag fetched when there is no checkout")
if(NOT ESP_SENDSPIN_CORE_DIR AND EXISTS ${CMAKE_SOURCE_DIR}/../esp-sendspin-core/src/json.h)
  set(ESP_SENDSPIN_CORE_DIR ${CMAKE_SOURCE_DIR}/../esp-sendspin-core)
endif()
if(NOT ESP_SENDSPIN_CORE_DIR)
  include(FetchContent)
  FetchContent_Declare(core GIT_REPOSITORY https://github.com/tobexyz/esp-sendspin-core.git GIT_TAG ${ESP_SENDSPIN_CORE_TAG})
  FetchContent_Populate(core)
  set(ESP_SENDSPIN_CORE_DIR ${core_SOURCE_DIR})
endif()

file(GLOB CORE_SRC ${ESP_SENDSPIN_CORE_DIR}/src/*.cpp)
add_library(sendspin_core STATIC ${CORE_SRC})
target_include_directories(sendspin_core PUBLIC ${ESP_SENDSPIN_CORE_DIR}/src)

file(GLOB SERVER_SRC ${CMAKE_SOURCE_DIR}/lib/server_core/src/*.cpp)
add_library(server_core STATIC ${SERVER_SRC})
target_include_directories(server_core PUBLIC ${CMAKE_SOURCE_DIR}/lib/server_core/src)
# minimp3 is a git submodule (git submodule update --init); only its header is used
if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/minimp3/minimp3.h)
  message(FATAL_ERROR "third_party/minimp3 is empty: run  git submodule update --init")
endif()
target_include_directories(server_core PRIVATE ${CMAKE_SOURCE_DIR}/third_party/minimp3)
# FAAD2 (AAC) is a git submodule too; its C sources are built here as a library with the same switches as tools/faad2_build.py gives the firmware: AAC LC and HE-AAC (SBR in
# its low power form, without parametric stereo: the stack that the full form needs is 40 to 65 KB), no MAIN, LTP, SSR, LD or DRM profiles
if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/faad2/libfaad/decoder.c)
  message(FATAL_ERROR "third_party/faad2 is empty: run  git submodule update --init")
endif()
file(GLOB FAAD_SRC ${CMAKE_SOURCE_DIR}/third_party/faad2/libfaad/*.c)
add_library(faad2 STATIC ${FAAD_SRC})
target_include_directories(faad2 PUBLIC ${CMAKE_SOURCE_DIR}/third_party/faad2/include)
target_include_directories(faad2 PRIVATE ${CMAKE_SOURCE_DIR}/third_party/faad2/libfaad)
target_compile_definitions(faad2 PRIVATE LC_ONLY_DECODER SBR_LOW_POWER HAVE_INTTYPES_H=1 HAVE_MEMCPY=1 HAVE_STRING_H=1 HAVE_STRINGS_H=1 HAVE_SYS_STAT_H=1 HAVE_SYS_TYPES_H=1 "PACKAGE_VERSION=\"2.11.4\"")
target_compile_options(faad2 PRIVATE -w)  # not our code
target_link_libraries(faad2 PUBLIC m)
target_link_libraries(server_core PUBLIC faad2)
target_link_libraries(server_core PUBLIC sendspin_core)

file(GLOB TEST_SRC ${CMAKE_SOURCE_DIR}/test/*.cpp)
add_executable(unit_tests ${TEST_SRC})
target_link_libraries(unit_tests server_core)
target_compile_definitions(unit_tests PRIVATE FIXTURE_DIR="${CMAKE_SOURCE_DIR}/test/fixtures")
target_include_directories(unit_tests PRIVATE ${CMAKE_SOURCE_DIR}/test)

enable_testing()
add_test(NAME unit_tests COMMAND unit_tests)
