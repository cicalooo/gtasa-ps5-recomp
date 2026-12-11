#!/usr/bin/env bash
# Host test of the first boot's install (ps5/src/install.c).
#   ps5/tests/install_test.sh "/path/to/your dump"
# Needs your own disc's default.xbe (it is copied into a scratch folder, never
# into the repo); the rest of the test disc is made up.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
dump=${1:?usage: install_test.sh DUMP_DIR (holding default.xbe)}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cc -std=c11 -D_DEFAULT_SOURCE -O2 -Wall -Wextra -Werror -I"$here/../src" \
    "$here/../src/install.c" "$here/install_test_main.c" -o "$work/install_test"
t=$work/install_test
fails=0
expect() {  # expect WHAT WANT GOT
    if [[ $2 == "$3" ]]; then echo "ok   $1"; else echo "FAIL $1: want $2, got $3"; fails=$((fails + 1)); fi
}

# A made-up disc around the real default.xbe: nested folders, an empty one,
# a name with spaces, sizes on and off sector and copy-chunk edges.
src=$work/disc
mkdir -p "$src/data/maps/LA" "$src/models" "$src/empty" "$src/audio/SFX"
cp "$dump/default.xbe" "$src/"
for n in 0 1 2047 2048 2049 1048575 1048576 3000001; do head -c $n /dev/urandom > "$src/models/f$n.bin"; done
for i in $(seq 1 120); do echo "file $i" > "$src/data/maps/LA/lae$i.ipl"; done
echo hello > "$src/audio/SFX/a name with spaces.txt"
echo cfg > "$src/data/HANDLING.CFG"

# The check: the release, a header-only edit (accepted), a code edit (refused).
expect "check: release" 1 "$($t check "$src/default.xbe")"
cp "$src/default.xbe" "$work/hdr.xbe"; printf '\x07' | dd of="$work/hdr.xbe" bs=1 seek=$((0x10C)) conv=notrunc status=none
expect "check: header edit" 1 "$($t check "$work/hdr.xbe")"
cp "$src/default.xbe" "$work/code.xbe"
off=$(python3 -I -c 'import struct,sys; x=open(sys.argv[1],"rb").read(); b=struct.unpack_from("<I",x,0x104)[0]; h=struct.unpack_from("<I",x,0x120)[0]-b; print(struct.unpack_from("<I",x,h+12)[0]+100)' "$work/code.xbe")
printf '\x90' | dd of="$work/code.xbe" bs=1 seek="$off" conv=notrunc status=none
expect "check: code edit" 0 "$($t check "$work/code.xbe")"

# Nothing to install.
mkdir -p "$work/t0/dump"
expect "nothing found" 1 "$($t install "$work/t0/game" "$work/t0/dump" | tail -1)"

# A folder dump, one folder down: moved; the next boot finds it installed.
mkdir -p "$work/t1/dump"; cp -r "$src" "$work/t1/dump/My Disc"
expect "folder: install" 0 "$($t install "$work/t1/game" "$work/t1/dump" | tail -1)"
diff -r "$src" "$work/t1/game" > /dev/null && expect "folder: same files" 0 0 || expect "folder: same files" 0 1
expect "folder: next boot" 0 "$($t install "$work/t1/game" "$work/t1/dump" | tail -1)"

# Images: plain, and a full disc dump's layout (file system at 0x18300000).
for layout in plain:0 full:0x18300000; do
    name=${layout%%:*}; offset=${layout#*:}
    mkdir -p "$work/$name/dump"
    python3 -I "$here/make_xiso.py" "$src" "$work/$name/dump/GTA San Andreas.ISO" --offset "$offset"
    out=$($t install "$work/$name/game" "$work/$name/dump")
    expect "image $name: install" 2 "$(tail -1 <<< "$out")"
    diff -r "$src" "$work/$name/game" > /dev/null && expect "image $name: same files" 0 0 \
        || expect "image $name: same files" 0 1
    [[ -e $work/$name/game.partial ]] && expect "image $name: no partial left" 0 1 || true
    expect "image $name: next boot" 0 "$($t install "$work/$name/game" "$work/$name/dump" | tail -1)"
done

# An image of another build: refused, nothing written.
bad=$work/baddisc; cp -r "$src" "$bad"; cp "$work/code.xbe" "$bad/default.xbe"
mkdir -p "$work/t3/dump"; python3 -I "$here/make_xiso.py" "$bad" "$work/t3/dump/other.xiso"
expect "image other build: refused" -1 "$($t install "$work/t3/game" "$work/t3/dump" | tail -1)"
[[ ! -e $work/t3/game && ! -e $work/t3/game.partial ]] && expect "image other build: nothing written" 0 0 \
    || expect "image other build: nothing written" 0 1

echo "$fails failure(s)"
exit $((fails > 0))
