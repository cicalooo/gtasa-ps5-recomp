# GTA San Andreas (Xbox, 54540082) static recompilation -- Linux host build (Phase 1.3).
#
#   tools/lift.sh /path/to/default.xbe      # writes generated/gen (gitignored)
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build
#   build/gtasa_recomp "/path/to/game dir"
cmake_minimum_required(VERSION 3.20)
project(gtasa_recomp C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT UNIX OR APPLE)
    message(FATAL_ERROR "Phase 1 targets the Linux host; the PS5 layer comes later under ps5/")
endif()

set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/xboxrecomp" CACHE PATH "xboxrecomp toolkit")
set(GTASA_GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/generated/gen" CACHE PATH "Lifted C from tools/lift.sh")
# -O2 (Phase 7): the game thread's own work is the limit on the console in busy
# scenes; on Linux -O2 takes 9.5% off the lifted code's CPU time over -O1 for
# 70% more compile time (gcc; the console's clang: 8 s instead of 7 for the
# largest file), the same memory. Guest memory stays volatile (MEM32 and the
# rest): without it the lifted spin loops are hoisted and the game hangs at boot.
set(GTASA_GEN_OPT "-O2" CACHE STRING "Optimisation level for the 2.3M lines of lifted C")

# Toolkit fixes not yet upstream (patches/xboxrecomp, see tools/apply_patches.sh).
file(GLOB GTASA_TOOLKIT_PATCHES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/patches/xboxrecomp/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${GTASA_TOOLKIT_PATCHES})
execute_process(COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tools/apply_patches.sh"
                RESULT_VARIABLE _gtasa_patch_rc)
if(NOT _gtasa_patch_rc EQUAL 0)
    message(FATAL_ERROR "tools/apply_patches.sh failed")
endif()

# D3D8LTCG title: the game's own lifted D3D writes NV2A pushbuffers, which the
# runtime's executor runs. The bundled D3D8 -> OpenGL HLE layer is never called.
set(XBOXRECOMP_BUILD_D3D8 OFF CACHE BOOL "" FORCE)
# Phase 2: the executor's Vulkan backend (RECOMP_PB_BACKEND=vulkan); the CPU
# rasteriser stays the default.
option(GTASA_VULKAN "Build the NV2A Vulkan backend" ON)
set(XBOXRECOMP_NV2A_VULKAN ${GTASA_VULKAN} CACHE BOOL "" FORCE)
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

if(NOT EXISTS "${GTASA_GEN_DIR}/recomp_dispatch.c")
    message(FATAL_ERROR "No lifted code in ${GTASA_GEN_DIR}: run tools/lift.sh first")
endif()
file(GLOB GTASA_GEN_SOURCES CONFIGURE_DEPENDS "${GTASA_GEN_DIR}/recomp_*.c")

# Lifted code: no warnings (2.3M lines of mechanical C), no strict aliasing
# (guest memory is read through casts), wrapping signed arithmetic like x86.
add_library(gtasa_gen OBJECT ${GTASA_GEN_SOURCES})
target_include_directories(gtasa_gen PRIVATE ${GTASA_GEN_DIR})
target_compile_options(gtasa_gen PRIVATE ${GTASA_GEN_OPT} -w -fno-strict-aliasing -fwrapv -g0)
target_compile_definitions(gtasa_gen PRIVATE RECOMP_GAME_NAME="GTA San Andreas")

add_executable(gtasa_recomp
    src/main.c
    src/recomp_manual.c
    src/gta_d3d.c
    src/gta_xapi.c
    src/gta_widescreen.c
    src/gta_hang.c
    src/gta_framerate.c
    src/gta_physics60.c
    src/gta_ps2fx.c
    src/gta_ps2light.c
    src/gta_usb.c
    src/gta_state.c
    src/gta_settings.c
    src/gta_mods.c
    src/gta_drawdist.c
    src/gta_options.c
    src/hostui/overlay.c
    $<TARGET_OBJECTS:gtasa_gen>
)
target_include_directories(gtasa_recomp PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${GTASA_GEN_DIR}
    ${XBOXRECOMP_DIR}/src
    ${XBOXRECOMP_DIR}/src/kernel
)
target_compile_options(gtasa_recomp PRIVATE -O2 -g -Wall -Wextra -Wno-unused-parameter -fno-strict-aliasing -fwrapv)
target_link_libraries(gtasa_recomp PRIVATE xboxrecomp m pthread)
# The settings overlay (src/hostui/): the toolkit's Vulkan presenter has the
# hooks; this build supplies overlay.h and the pass.
if(TARGET xbox_nv2a_vulkan)
    target_compile_definitions(xbox_nv2a_vulkan PRIVATE XBOXRECOMP_HAVE_OVERLAY=1)
    target_include_directories(xbox_nv2a_vulkan PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/hostui)
    find_package(Vulkan REQUIRED)
    target_sources(gtasa_recomp PRIVATE src/hostui/overlay_vk.c)
    target_link_libraries(gtasa_recomp PRIVATE Vulkan::Vulkan)
    # Texture packs (PlayStation button prompts, mods): the Vulkan host's PNG
    # reader and levels, which the toolkit stubs (patch 0023 makes them weak)
    find_package(ZLIB REQUIRED)
    target_sources(gtasa_recomp PRIVATE src/hostui/texpack_host.c src/gta_texpacks.c)
    target_link_libraries(gtasa_recomp PRIVATE ZLIB::ZLIB)
    target_compile_definitions(gtasa_recomp PRIVATE
        "GTASA_ASSETS_DEFAULT=\"${CMAKE_CURRENT_SOURCE_DIR}/assets\"")
endif()
