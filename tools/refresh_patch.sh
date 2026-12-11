#!/usr/bin/env bash
# Rewrite a patch of patches/xboxrecomp from vendor/xboxrecomp as it is on
# disk. usage: tools/refresh_patch.sh [patch]  (a file name in
# patches/xboxrecomp, or a unique prefix such as 0009; default: the last one)
#
# The patch's header (everything up to its first "---" line) is kept. Its diff
# becomes the tree on disk, with the patches after it taken back out (in a
# scratch index; they must still reverse-apply), against the pin plus the
# patches before it. The checkout itself is not touched.
#
# Working on the toolkit: edit vendor/xboxrecomp, run this for the patch the
# edit belongs to, and the configure check (tools/apply_patches.sh) finds the
# series whole again. To start a new patch, create it holding only a header
# ending in a "---" line, then run this.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
v="$root/vendor/xboxrecomp"
shopt -s nullglob
patches=("$root"/patches/xboxrecomp/*.patch)
n=${#patches[@]}
if [ "$n" -eq 0 ]; then
    echo "no patches in patches/xboxrecomp" >&2
    exit 1
fi
k=$((n - 1))
if [ $# -gt 0 ]; then
    k=-1
    for ((i = 0; i < n; i++)); do
        case "$(basename "${patches[i]}")" in
            "$1"*)
                if [ "$k" -ge 0 ]; then
                    echo "\"$1\" names more than one patch" >&2
                    exit 1
                fi
                k=$i ;;
        esac
    done
    if [ "$k" -lt 0 ]; then
        echo "no patch named \"$1\" in patches/xboxrecomp" >&2
        exit 1
    fi
fi
target=${patches[k]}
if ! grep -q '^---$' "$target"; then
    echo "$(basename "$target") has no header ending in a \"---\" line" >&2
    exit 1
fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# The tree on disk, less the patches after the target.
export GIT_INDEX_FILE="$tmp/cur"
git -C "$v" read-tree HEAD
git -C "$v" add -A
for ((i = n - 1; i > k; i--)); do
    if ! git -C "$v" apply --cached --reverse "${patches[i]}" 2>"$tmp/err"; then
        echo "$(basename "${patches[i]}") does not come back out of the tree on disk;" \
             "the edit overlaps it" >&2
        cat "$tmp/err" >&2
        exit 1
    fi
done
cur=$(git -C "$v" write-tree)

# The pin plus the patches before the target.
export GIT_INDEX_FILE="$tmp/series"
git -C "$v" read-tree HEAD
for ((i = 0; i < k; i++)); do
    git -C "$v" apply --cached "${patches[i]}"
done
base=$(git -C "$v" write-tree)
unset GIT_INDEX_FILE

if git -C "$v" diff --quiet "$base" "$cur"; then
    echo "vendor/xboxrecomp has nothing for $(basename "$target") beyond the patches" \
         "before it" >&2
    exit 1
fi
{
    sed '/^---$/q' "$target"
    git -C "$v" diff "$base" "$cur"
} > "$tmp/new"
mv "$tmp/new" "$target"
echo "rewrote $(basename "$target"):$(git -C "$v" diff --shortstat "$base" "$cur")"
