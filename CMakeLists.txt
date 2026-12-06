cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" TM_VERSION)
string(STRIP "${TM_VERSION}" TM_VERSION)

project(ThunderMan VERSION ${TM_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(TM_WITH_SDL "Build the SDL3 frontend (window, audio, input)" ON)

include(FetchContent)
if(TM_WITH_SDL)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.22
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(SDL3)
endif()

add_library(tmcore STATIC
  src/core/backup.cpp
  src/core/bus.cpp
  src/core/cdblock.cpp
  src/core/disc.cpp
  src/core/hle_bios.cpp
  src/core/saturn.cpp
  src/core/scu.cpp
  src/core/sh2.cpp
  src/core/sh2_onchip.cpp
  src/core/smpc.cpp
  src/core/vdp1.cpp
  src/core/vdp2.cpp
  src/core/scsp.cpp
)
target_include_directories(tmcore PUBLIC src)
target_compile_definitions(tmcore PUBLIC TM_VERSION="${TM_VERSION}" _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(tmcore PRIVATE /W4 /wd4100 /wd4244 /wd4245 /wd4267 /wd4389 /wd4127 /permissive-)
else()
  target_compile_options(tmcore PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

add_executable(ThunderMan src/main.cpp)
target_link_libraries(ThunderMan PRIVATE tmcore)
if(TM_WITH_SDL)
  target_sources(ThunderMan PRIVATE src/frontend/sdl_frontend.cpp)
  target_compile_definitions(ThunderMan PRIVATE TM_WITH_SDL=1)
  target_link_libraries(ThunderMan PRIVATE SDL3::SDL3-static)
endif()

enable_testing()
add_executable(sh2_tests tests/sh2_tests.cpp)
target_link_libraries(sh2_tests PRIVATE tmcore)
add_test(NAME sh2_tests COMMAND sh2_tests)
