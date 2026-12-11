#!/usr/bin/env bash
# GTA San Andreas (Xbox recomp) for the PlayStation 5 - glslang at a pinned release.
# Adapted from griches/PS5_Burnout3's ps5/tools/setup-glslang.sh (MIT).
#
#   ps5/tools/setup-glslang.sh   fetch it into $deps/.deps/glslang (once a release), print the path
#
# The toolkit's Vulkan backend writes the NV2A's vertex programs and register
# combiners as GLSL at run time and compiles them with glslang's C interface;
# built without the SPIR-V optimiser (ENABLE_OPT=OFF), so no SPIRV-Tools.
# SPDX-License-Identifier: MIT
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/deps.sh"
glslang="$cache/glslang"
tag=16.6.0
if [[ ! -f $glslang/.ps5-glslang || $(<"$glslang/.ps5-glslang") != "$tag" ]]; then
    {
        rm -rf "$glslang"
        git clone -q --depth 1 -b "$tag" https://github.com/KhronosGroup/glslang.git "$glslang"
    } >&2
    echo "$tag" > "$glslang/.ps5-glslang"
fi
echo "$glslang"
