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

# Musashi 68000 core (MIT) for the Saturn sound CPU. The opcode handlers are
# generated at build time by m68kmake from m68k_in.c.
FetchContent_Declare(musashi
  GIT_REPOSITORY https://github.com/kstenerud/Musashi.git
  GIT_TAG 313ebf1bd9f4d0d93341eb5ce21fd8a119e9dbdd
  SOURCE_SUBDIR no-cmake)
FetchContent_MakeAvailable(musashi)
set(MUSASHI_GEN ${CMAKE_BINARY_DIR}/musashi-gen)
file(MAKE_DIRECTORY ${MUSASHI_GEN})
add_executable(m68kmake ${musashi_SOURCE_DIR}/m68kmake.c)
target_compile_definitions(m68kmake PRIVATE _CRT_SECURE_NO_WARNINGS)
add_custom_command(
  OUTPUT ${MUSASHI_GEN}/m68kops.c ${MUSASHI_GEN}/m68kops.h
  COMMAND m68kmake ${MUSASHI_GEN} ${musashi_SOURCE_DIR}/m68k_in.c
  DEPENDS m68kmake ${musashi_SOURCE_DIR}/m68k_in.c
  COMMENT "Generating Musashi opcode tables")
add_library(musashi STATIC
  ${musashi_SOURCE_DIR}/m68kcpu.c
  ${musashi_SOURCE_DIR}/softfloat/softfloat.c
  ${MUSASHI_GEN}/m68kops.c)
target_include_directories(musashi PUBLIC ${musashi_SOURCE_DIR} ${MUSASHI_GEN})
target_compile_definitions(musashi PUBLIC
  M68K_EMULATE_010=0 M68K_EMULATE_EC020=0 M68K_EMULATE_020=0
  M68K_EMULATE_030=0 M68K_EMULATE_040=0 _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(musashi PRIVATE /w)
else()
  target_compile_options(musashi PRIVATE -w)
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
target_link_libraries(tmcore PUBLIC musashi)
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
