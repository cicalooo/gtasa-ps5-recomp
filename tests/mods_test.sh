#!/usr/bin/env bash
# Host test of the mods folder (src/gta_mods.c). Usage: tests/mods_test.sh [OUTDIR]
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
out=${1:-${TMPDIR:-/tmp}/mods_test}
rm -rf "$out/mods"
mkdir -p "$out"
cc -std=c11 -O1 -Wall -Wextra -Werror -I"$root/src" -I"$root/vendor/xboxrecomp/src/kernel" \
    -o "$out/mods_test" "$root/tests/mods_test.c" "$root/src/gta_mods.c"
"$out/mods_test" "$out"
