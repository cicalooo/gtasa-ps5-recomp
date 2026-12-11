#!/usr/bin/env bash
# Host test of the settings overlay (no Vulkan). Usage: tests/overlay_test.sh [OUTDIR]
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
out=${1:-${TMPDIR:-/tmp}/overlay_test}
mkdir -p "$out"
cc -std=gnu11 -O1 -Wall -Wextra -Werror -I"$root/src" -o "$out/overlay_test" \
    "$root/tests/overlay_test.c" "$root/src/hostui/overlay.c" "$root/src/gta_settings.c" \
    "$root/src/gta_options.c" -lpthread
"$out/overlay_test" "$out"
echo "pictures: $out/overlay_0.bmp $out/overlay_1.bmp"
