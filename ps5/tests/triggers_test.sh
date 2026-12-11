#!/usr/bin/env bash
# Host test of the adaptive trigger mapping (ps5/game/triggers.c).
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ps5=$(dirname "$here"); root=$(dirname "$ps5")
out=${TMPDIR:-/tmp}/triggers_test.$$
cc -std=c11 -O1 -Wall -Wextra -Werror -I"$root/src" -o "$out" "$here/triggers_test.c" "$ps5/game/triggers.c" "$root/src/gta_settings.c" -lm -lpthread
trap 'rm -f "$out"' EXIT
"$out"
