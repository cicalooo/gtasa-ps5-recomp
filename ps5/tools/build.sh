#!/usr/bin/env bash
# GTA San Andreas (Xbox recomp) for the PlayStation 5 - build the title into dist/PPSA99540/.
# Adapted from griches/PS5_Burnout3's ps5/tools/build.sh (MIT).
#
#   ps5/tools/build.sh [ninja targets]      (default: gtasa_recomp, the title)
#
# Configures the project (once) with the payload SDK's CMake toolchain and
# ps5/cmake/ps5-game.cmake, which gives it SDL2 with the console's drivers,
# glslang, RADV's Vulkan headers and entry points, and the title's link
# (ps5/tools/link-title.sh). The toolkit's patches are applied by the
# project's own configure (tools/apply_patches.sh). The lifted game code
# (generated/gen) comes from your own default.xbe (tools/lift.sh).
#
#   PS5_BUILD_DIR    the build tree (default build-ps5)
#   PS5_DEPS         the dependencies' folder (default ../deps: ps5/tools/deps.sh)
#
# SPDX-License-Identifier: MIT
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/deps.sh"
vulkan=$(cd -- "${PS5_VULKAN_DIR:-$deps/PS5_Vulkan}" && pwd)
sdl=$(bash "$ps5/tools/setup-sdl.sh")
glslang=$(bash "$ps5/tools/setup-glslang.sh")
sdk=$(bash "$ps5/tools/setup-sdk.sh")
build=${PS5_BUILD_DIR:-$root/build-ps5}
ninja=$(command -v ninja)
export PS5_CLANG=${PS5_CLANG:-$(command -v clang || true)}
[[ -f $root/generated/gen/recomp_dispatch.c ]] || { echo "no lifted code: run tools/lift.sh first" >&2; exit 2; }
[[ -f $vulkan/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a ]] ||
    { echo "no RADV release archive in $vulkan (PS5_Vulkan: make radv)" >&2; exit 2; }
[[ -x $vulkan/build/host/ps5-native-tool ]] || {
    # PS5_Vulkan's host tool (ELF -> the console's signed format), built with its runtime module
    bash "$vulkan/tools/rebuild-libc.sh" >&2
    mkdir -p "$vulkan/build/host"
    cp "$vulkan/build/runtime-shim/ps5-native-tool" "$vulkan/build/host/ps5-native-tool"
}
if [[ ! -f $build/build.ninja ]]; then
    mkdir -p "$build"
    cmake -S "$root" -B "$build" -G Ninja -DCMAKE_MAKE_PROGRAM="$ninja" \
        -DCMAKE_TOOLCHAIN_FILE="$sdk/toolchain/prospero.cmake" \
        -DCMAKE_PROJECT_gtasa_recomp_INCLUDE="$ps5/cmake/ps5-game.cmake" \
        -DPS5_PORT_DIR="$root" -DPS5_VULKAN_DIR="$vulkan" -DSDL_DIR="$sdl" -DGLSLANG_DIR="$glslang" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_VERBOSE_MAKEFILE=OFF > "$build/configure.log" 2>&1 \
        || { tail -60 "$build/configure.log" >&2; exit 1; }
fi
"$ninja" -C "$build" "${@:-gtasa_recomp}"
