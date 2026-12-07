cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" TM_VERSION)
string(STRIP "${TM_VERSION}" TM_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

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

  # Dear ImGui (MIT): launcher and in-game menu
  FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(imgui)
  add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
  target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
  target_link_libraries(imgui PUBLIC SDL3::SDL3-static)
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
if(CMAKE_CROSSCOMPILING)
  # m68kmake must run on the build machine: cross builds (Android) take the one
  # from a native build, e.g. -DTM_M68KMAKE=build/m68kmake.exe
  if(NOT TM_M68KMAKE)
    message(FATAL_ERROR "Cross build: set TM_M68KMAKE to a native m68kmake (build the desktop version first)")
  endif()
  set(M68KMAKE_CMD ${TM_M68KMAKE})
  set(M68KMAKE_DEP ${TM_M68KMAKE})
else()
  add_executable(m68kmake ${musashi_SOURCE_DIR}/m68kmake.c)
  target_compile_definitions(m68kmake PRIVATE _CRT_SECURE_NO_WARNINGS)
  set(M68KMAKE_CMD m68kmake)
  set(M68KMAKE_DEP m68kmake)
endif()
add_custom_command(
  OUTPUT ${MUSASHI_GEN}/m68kops.c ${MUSASHI_GEN}/m68kops.h
  COMMAND ${M68KMAKE_CMD} ${MUSASHI_GEN} ${musashi_SOURCE_DIR}/m68k_in.c
  DEPENDS ${M68KMAKE_DEP} ${musashi_SOURCE_DIR}/m68k_in.c
  COMMENT "Generating Musashi opcode tables")
add_library(musashi STATIC
  ${musashi_SOURCE_DIR}/m68kcpu.c
  ${musashi_SOURCE_DIR}/softfloat/softfloat.c
  src/core/m68k_state.c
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
  src/core/cheats.cpp
  src/core/savestate.cpp
  src/core/disc.cpp
  src/core/hle_bios.cpp
  src/core/lz.cpp
  src/core/rewind.cpp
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

if(ANDROID)
  # SDL's Java activity loads the program as libmain.so
  add_library(ThunderMan SHARED src/main.cpp src/frontend/android.cpp)
  set_target_properties(ThunderMan PROPERTIES OUTPUT_NAME main)
  target_link_libraries(ThunderMan PRIVATE android log)
else()
  if(WIN32)
    add_executable(ThunderMan src/main.cpp src/frontend/res/thunderman.rc)  # icon
  else()
    add_executable(ThunderMan src/main.cpp)
  endif()
endif()
target_link_libraries(ThunderMan PRIVATE tmcore)
if(TM_WITH_SDL)
  target_sources(ThunderMan PRIVATE
    src/frontend/sdl_frontend.cpp
    src/frontend/config.cpp
    src/frontend/upscale.cpp
    src/frontend/ui.cpp
    src/frontend/gpu_filters.cpp
    src/frontend/mapper.cpp
    src/frontend/cages.cpp
    src/frontend/states.cpp
    src/frontend/progress.cpp
    src/frontend/touch.cpp src/frontend/touch_menu.cpp)
  target_compile_definitions(ThunderMan PRIVATE TM_WITH_SDL=1)
  target_link_libraries(ThunderMan PRIVATE SDL3::SDL3-static imgui)
  if(MSVC)
    target_compile_options(ThunderMan PRIVATE /utf-8)
  endif()
endif()

if(NOT ANDROID)
  enable_testing()
  add_executable(sh2_tests tests/sh2_tests.cpp)
  target_link_libraries(sh2_tests PRIVATE tmcore)
  add_test(NAME sh2_tests COMMAND sh2_tests)
  add_executable(vdp2_tests tests/vdp2_tests.cpp)
  target_link_libraries(vdp2_tests PRIVATE tmcore)
  add_test(NAME vdp2_tests COMMAND vdp2_tests)
  add_executable(rewind_tests tests/rewind_tests.cpp)
  target_link_libraries(rewind_tests PRIVATE tmcore)
  add_test(NAME rewind_tests COMMAND rewind_tests)
  add_executable(lz_tests tests/lz_tests.cpp)
  target_link_libraries(lz_tests PRIVATE tmcore)
  add_test(NAME lz_tests COMMAND lz_tests)
endif()
