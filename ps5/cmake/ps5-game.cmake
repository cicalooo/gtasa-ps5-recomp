# GTA San Andreas (Xbox recomp) for the PlayStation 5 - the console build.
# Adapted from griches/PS5_Burnout3's ps5/cmake/ps5-game.cmake (MIT).
#
# Included right after the top-level project() (ps5/tools/build.sh passes
# CMAKE_PROJECT_gtasa_recomp_INCLUDE), with the payload SDK's toolchain file,
# so everything below applies to the toolkit, the lifted code and our sources:
#
#   - the console layer (ps5/src) as ps5_platform, linked whole;
#   - SDL2 from source with the console's drivers (ps5/sdl, ps5/patches/sdl.patch);
#   - glslang from source, without the SPIR-V optimiser;
#   - Vulkan: RADV linked into the title (PS5_Vulkan's release archive), its
#     headers, and a definition of each vk* command (ps5/tools/vk-trampolines.py)
#     resolved through vk_icdGetInstanceProcAddr, since there is no loader;
#   - the link: ps5/tools/link-title.sh (PS5_Vulkan's recipe), which also
#     packages dist/PPSA99540.
#
# SPDX-License-Identifier: MIT

foreach(required PS5_PORT_DIR PS5_VULKAN_DIR SDL_DIR GLSLANG_DIR PS5_PAYLOAD_SDK)
    if(NOT ${required})
        message(FATAL_ERROR "ps5-game.cmake: ${required} is not set (use ps5/tools/build.sh)")
    endif()
endforeach()
set(ps5 ${PS5_PORT_DIR}/ps5)
set(XBOXRECOMP_DIR "${PS5_PORT_DIR}/vendor/xboxrecomp" CACHE PATH "xboxrecomp toolkit")

# The console's CPU is Zen 2. Sections per function for the linker's GC.
add_compile_options(-ffunction-sections -fdata-sections -fno-omit-frame-pointer -march=znver2)
# The guest registers in one thread-local block (patch 0020): the console's
# titles have emulated TLS only, a call per access
add_compile_options("SHELL:-include ${XBOXRECOMP_DIR}/src/platform/recomp_regfile.h")
# The console's loader runs .init_array, which the SDK's driver turns off
# (constructors: ps5/src/startup.c)
set(CMAKE_C_COMPILER_LAUNCHER sh ${ps5}/tools/cc-init-array.sh)
set(CMAKE_CXX_COMPILER_LAUNCHER sh ${ps5}/tools/cc-init-array.sh)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
# <malloc.h> and <alloca.h> as Linux sources expect them
include_directories(BEFORE ${ps5}/include)

# Vulkan's headers (RADV's release), and one definition per command
set(ps5_vulkan_headers ${PS5_VULKAN_DIR}/.deps/native/radv-release/include)
set(ps5_vk_trampolines ${CMAKE_BINARY_DIR}/ps5/vk_trampolines.c)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(OUTPUT ${ps5_vk_trampolines}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/ps5
    COMMAND ${Python3_EXECUTABLE} -I ${ps5}/tools/vk-trampolines.py
            ${ps5_vulkan_headers}/vulkan/vulkan_core.h ${ps5_vk_trampolines}
    DEPENDS ${ps5}/tools/vk-trampolines.py ${ps5_vulkan_headers}/vulkan/vulkan_core.h
    COMMENT "Vulkan entry points for a title with no loader")

# The console layer: klog, the pad, sound, start-up, the working folder, the
# code copy the fault decoder reads, the libc names no module exports
set(ps5_platform_archive ${CMAKE_BINARY_DIR}/libps5_platform.a)
add_library(ps5_platform STATIC
    ${ps5}/src/platform.c
    ${ps5}/src/shims.c
    ${ps5}/src/startup.c
    ${ps5}/src/install.c
    ${ps5}/src/install_screen.c
    ${ps5}/src/screen_vk.c
    ${ps5}/src/paths.c
    ${ps5}/src/codecopy.c
    ${ps5_vk_trampolines})
target_include_directories(ps5_platform PUBLIC ${ps5}/src)
target_include_directories(ps5_platform PRIVATE ${ps5_vulkan_headers})
file(READ ${ps5}/sce_sys/param.json param_json)
string(JSON PS5_TITLE_NAME GET "${param_json}" localizedParameters en-US titleName)
string(JSON PS5_TITLE_ID GET "${param_json}" titleId)
target_compile_definitions(ps5_platform PRIVATE "PS5_TITLE_NAME=\"${PS5_TITLE_NAME}\""
    "PS5_TITLE_ID=\"${PS5_TITLE_ID}\"")
set_target_properties(ps5_platform PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
target_include_directories(ps5_platform PRIVATE ${PS5_VULKAN_DIR}/.deps/native/zlib/root/usr/include)
# The game's texture packs (src/hostui/texpack_host.c) find this zlib; the
# link takes the copy in the RADV archive (link-title.sh drops libz.a)
set(ZLIB_INCLUDE_DIR ${PS5_VULKAN_DIR}/.deps/native/zlib/root/usr/include CACHE PATH "" FORCE)
set(ZLIB_LIBRARY ${PS5_VULKAN_DIR}/.deps/native/zlib/root/usr/lib/libz.a CACHE FILEPATH "" FORCE)

# SDL2 with the console's video (VK_KHR_display), audio and pad drivers
set(SDL_PS5_PORT_DIR ${ps5}/sdl CACHE INTERNAL "")
set(SDL_PS5_PLATFORM_DIR ${ps5}/src CACHE INTERNAL "")
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL2_DISABLE_SDL2MAIN ON CACHE BOOL "" FORCE)
set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "" FORCE)
foreach(off SDL_SHARED SDL_TEST SDL_TESTS
        SDL_X11 SDL_WAYLAND SDL_KMSDRM SDL_RPI SDL_VIVANTE SDL_OFFSCREEN SDL_DUMMYVIDEO SDL_DIRECTFB
        SDL_OPENGL SDL_OPENGLES SDL_VULKAN
        SDL_OSS SDL_ALSA SDL_JACK SDL_ESD SDL_ARTS SDL_NAS SDL_PIPEWIRE SDL_PULSEAUDIO SDL_SNDIO SDL_FUSIONSOUND
        SDL_DISKAUDIO SDL_DUMMYAUDIO SDL_LIBSAMPLERATE
        SDL_DBUS SDL_IBUS SDL_LIBUDEV SDL_HIDAPI SDL_HIDAPI_LIBUSB SDL_HIDAPI_JOYSTICK SDL_VIRTUAL_JOYSTICK
        SDL_SYSTEM_ICONV SDL_LIBICONV SDL_RPATH SDL_SENSOR SDL_HAPTIC SDL_POWER)
    set(${off} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory(${SDL_DIR} ${CMAKE_BINARY_DIR}/SDL2 EXCLUDE_FROM_ALL)
target_include_directories(ps5_platform PRIVATE ${SDL_DIR}/include
    ${CMAKE_BINARY_DIR}/SDL2/include-config-release)   # (the install screen, screen_vk.c)
if(NOT TARGET SDL2::SDL2)
    add_library(SDL2::SDL2 ALIAS SDL2-static)
endif()
set(SDL2_INCLUDE_DIRS ${CMAKE_BINARY_DIR}/SDL2/include ${CMAKE_BINARY_DIR}/SDL2/include/SDL2
    ${CMAKE_BINARY_DIR}/SDL2/include-config-release)
include_directories(${SDL2_INCLUDE_DIRS})
set(SDL2_DIR ${ps5}/cmake/sdl2 CACHE PATH "" FORCE)

# find_package(Vulkan): the headers, and the console layer's archive (the
# trampolines) as its library
set(Vulkan_INCLUDE_DIR ${ps5_vulkan_headers} CACHE PATH "" FORCE)
set(Vulkan_LIBRARY ${ps5_platform_archive} CACHE FILEPATH "" FORCE)

# glslang, for the backend's run-time GLSL (no SPIR-V optimiser, no tools)
enable_language(CXX)
foreach(off ENABLE_OPT ENABLE_GLSLANG_BINARIES ENABLE_SPVREMAPPER ENABLE_CTEST GLSLANG_TESTS
        GLSLANG_ENABLE_INSTALL ENABLE_HLSL BUILD_EXTERNAL ENABLE_PCH)
    set(${off} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory(${GLSLANG_DIR} ${CMAKE_BINARY_DIR}/glslang EXCLUDE_FROM_ALL)
set(glslang_DIR ${ps5}/cmake/glslang CACHE PATH "" FORCE)

set(GTASA_VULKAN ON CACHE BOOL "" FORCE)

# The title's link: PS5_Vulkan's recipe, then the title folder
foreach(language C CXX)
    set(CMAKE_${language}_LINK_EXECUTABLE
        "bash ${ps5}/tools/link-title.sh ${CMAKE_BINARY_DIR} ${PS5_VULKAN_DIR} ${PS5_PAYLOAD_SDK} --whole-archive ${ps5_platform_archive} --no-whole-archive <OBJECTS> <LINK_LIBRARIES>")
endforeach()

function(ps5_late_fixes)
    add_dependencies(gtasa_recomp ps5_platform)
    # the game's PS5-only parts (they read src/'s game state, call the platform)
    target_sources(gtasa_recomp PRIVATE ${ps5}/game/controller.c ${ps5}/game/triggers.c
        ${ps5}/game/touchpad.c)
    set_property(TARGET gtasa_recomp APPEND PROPERTY LINK_DEPENDS ${ps5_platform_archive})
    # the title folder's sce_sys (link-title.sh copies it at each link)
    set_property(TARGET gtasa_recomp APPEND PROPERTY LINK_DEPENDS
        ${ps5}/sce_sys/param.json ${ps5}/sce_sys/icon0.png ${ps5}/sce_sys/pic0.dds ${ps5}/sce_sys/pic1.dds)
    # the installer payload, built at each link (ps5/payload/installer)
    set_property(TARGET gtasa_recomp APPEND PROPERTY LINK_DEPENDS
        ${ps5}/payload/installer/installer.c ${ps5}/src/install.c ${ps5}/src/install.h
        ${ps5}/payload/common/launch.c ${ps5}/payload/common/launch.h)
endfunction()
cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL ps5_late_fixes)
