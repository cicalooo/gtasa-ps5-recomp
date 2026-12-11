#!/usr/bin/env bash
# Host test of the texture packs' PNG reader and levels (src/hostui/texpack_host.c).
# Usage: tests/texpack_test.sh [OUTDIR]
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
out=${1:-${TMPDIR:-/tmp}/texpack_test}
mkdir -p "$out"
python3 -I "$root/tests/texpack_pngs.py" "$out"
cc -std=c11 -O1 -Wall -Wextra -Werror -I"$root/vendor/xboxrecomp/src/kernel" -o "$out/texpack_test" \
    "$root/tests/texpack_test.c" "$root/src/hostui/texpack_host.c" -lz -lm
"$out/texpack_test" "$out"
