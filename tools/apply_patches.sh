#!/usr/bin/env bash
# Apply patches/xboxrecomp/*.patch to the pinned vendor/xboxrecomp checkout, in
# name order. Idempotent. Run by CMake at configure time; safe to run by hand.
#
# The series is checked whole, so a patch may change lines an earlier one
# changed: the toolkit's tree on disk (tracked and new files; .gitignore'd ones
# aside) is compared with the pin plus the first k patches, each built in a
# scratch index, never touching the checkout. With the whole series nothing is
# done; with the first k the rest are applied; anything else is local edits
# (or a new pin) and nothing is touched. Working on the toolkit: edit
# vendor/xboxrecomp, then tools/refresh_patch.sh [patch] folds the edits into
# that patch (the last by default).
#
# Each patch is a toolkit fix this project needs before upstream has it. When
# the submodule moves to a release that contains one, delete the patch.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
v="$root/vendor/xboxrecomp"
shopt -s nullglob
patches=("$root"/patches/xboxrecomp/*.patch)
n=${#patches[@]}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# The tree on disk.
cur=$(GIT_INDEX_FILE="$tmp/cur" git -C "$v" read-tree HEAD \
      && GIT_INDEX_FILE="$tmp/cur" git -C "$v" add -A \
      && GIT_INDEX_FILE="$tmp/cur" git -C "$v" write-tree)

# The pin, then the pin plus each patch in turn.
export GIT_INDEX_FILE="$tmp/series"
git -C "$v" read-tree HEAD
trees=("$(git -C "$v" write-tree)")
for p in "${patches[@]}"; do
    if ! git -C "$v" apply --cached "$p" 2>"$tmp/err"; then
        echo "xboxrecomp patch does not apply over the pin and the patches before it:" \
             "$(basename "$p")" >&2
        cat "$tmp/err" >&2
        exit 1
    fi
    trees+=("$(git -C "$v" write-tree)")
done
unset GIT_INDEX_FILE

k=-1
for ((i = n; i >= 0; i--)); do
    if [ "${trees[i]}" = "$cur" ]; then
        k=$i
        break
    fi
done
if [ "$k" -lt 0 ]; then
    echo "xboxrecomp tree is not the pin plus the first patches of the series: local" \
         "edits in vendor/xboxrecomp (tools/refresh_patch.sh [patch] folds them into" \
         "a patch), or a new pin" >&2
    exit 1
fi
for ((i = 0; i < k; i++)); do
    echo "xboxrecomp patch present: $(basename "${patches[i]}")"
done
for ((i = k; i < n; i++)); do
    git -C "$v" apply "${patches[i]}"
    echo "xboxrecomp patch applied: $(basename "${patches[i]}")"
done
