# GTA San Andreas (Xbox recomp) for the PlayStation 5 - where the console's
# build dependencies live (sourced by the other tools). Outside the repository,
# next to it: ../deps (PS5_DEPS overrides), with the checkouts
#   PS5_PayloadSDK   mihawk-99/PS5_PayloadSDK, the payload SDK fork
#   PS5_Vulkan       mihawk-99/PS5_Vulkan, RADV's release archive, its link recipe, CRT and tools
#   PS5_Mesa         mihawk-99/PS5_Mesa, RADV's source (PS5_Vulkan's tools/build-radv.sh)
# and .deps/ for what the tools install (the SDK, SDL2, glslang).
# SPDX-License-Identifier: MIT
ps5=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
root=$(dirname "$ps5")
deps=${PS5_DEPS:-$(cd -- "$root/.." && pwd)/deps}
cache="$deps/.deps"
