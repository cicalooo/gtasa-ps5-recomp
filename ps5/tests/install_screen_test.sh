#!/usr/bin/env bash
# Host test of the install screen (ps5/src/install_screen.c) with the
# installer payload: a stand-in payload loader (fake_loader.py) runs the
# payload built for the host, so the job, the status, the picture and the
# start-again handshake run as on the console; then the same without a loader
# (the title unpacks by itself).
#   ps5/tests/install_screen_test.sh "/path/to/your dump"
# No display needed (SDL's dummy driver: no screen, pictures still drawn and
# dumped); with WAYLAND_DISPLAY set and SDL_VIDEODRIVER=wayland the screen is
# shown through Vulkan too.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
dump=${1:?usage: install_screen_test.sh DUMP_DIR (holding default.xbe)}
work=$(mktemp -d)
loader=
trap '[[ -n $loader ]] && kill $loader 2>/dev/null; rm -rf "$work"' EXIT
flags=(-std=c11 -D_DEFAULT_SOURCE -O2 -Wall -Wextra -Werror -I"$here/../src")
cc "${flags[@]}" -I"$here/../payload/common" "$here/../payload/installer/installer.c" "$here/../src/install.c" \
    "$here/../payload/common/launch.c" -o "$work/payload"
cc "${flags[@]}" $(pkg-config --cflags sdl2) "$here/install_screen_test_main.c" "$here/../src/install_screen.c" \
    "$here/../src/screen_vk.c" "$here/../src/install.c" $(pkg-config --libs sdl2 vulkan) -lpthread -o "$work/screen"
fails=0
expect() {  # expect WHAT WANT GOT
    if [[ $2 == "$3" ]]; then echo "ok   $1"; else echo "FAIL $1: want $2, got $3"; fails=$((fails + 1)); fi
}
# picture checks: pixels of a colour inside the progress bar, and of the text colour anywhere
bar() {  # bar PPM R G B -> how many bar pixels have that colour
    python3 -I - "$@" <<'PY'
import sys
p, r, g, b = sys.argv[1], *map(int, sys.argv[2:5])
d = open(p, "rb").read().split(b"\n", 3)[3]
w = 960
print(sum(1 for y in range(250, 276) for x in range(64, 896) if d[3*(y*w+x):3*(y*w+x)+3] == bytes((r, g, b))))
PY
}
has_text() { python3 -I -c 'import sys; d=open(sys.argv[1],"rb").read().split(b"\n",3)[3]; print(int(bytes((236,236,236)) in d))' "$1"; }

src=$work/disc
mkdir -p "$src/data/maps" "$src/models" "$src/audio"
cp "$dump/default.xbe" "$src/"
for i in $(seq 1 40); do echo "file $i" > "$src/data/maps/m$i.ipl"; done
head -c 60000000 /dev/urandom > "$src/audio/big.bin"
title=$work/homebrew/PPSA99540
mkdir -p "$title/dump" "$title/payloads"
python3 -I "$here/make_xiso.py" "$src" "$title/dump/disc.iso"
cp "$work/payload" "$title/payloads/gtasa-installer.elf"

export GTASA_INSTALLER_ROOTS=$work/homebrew GTASA_INSTALLER_SLOW_MS=15 GTASA_PAYLOAD_PORT=$((20000 + RANDOM % 20000))
export GTASA_INSTALL_SCREEN_DUMP=$work/pic SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-dummy}
mkdir -p "$work/loader"
python3 -I "$here/fake_loader.py" "$GTASA_PAYLOAD_PORT" "$work/loader" > "$work/loader.log" 2>&1 &
loader=$!
sleep 0.5

# Through the payload: installed, the title asks to be started again and is.
out=$("$work/screen" "$title" "$title/dump/disc.iso" 2> "$work/screen1.err")
expect "payload: result relaunch" 0 "$(tail -1 <<< "$out")"
grep -q "running" "$work/loader.log" && expect "payload: sent to the loader" 0 0 || expect "payload: sent to the loader" 0 1
diff -r "$src" "$title/Grand Theft Auto - San Andreas" > /dev/null && expect "payload: same files" 0 0 \
    || expect "payload: same files" 0 1
for _ in $(seq 1 50); do [[ -e $title/.installer/launched ]] && break; sleep 0.1; done
expect "payload: started again" PPSA99540 "$(cat "$title/.installer/launched" 2>/dev/null)"
expect "payload: picture, bar part done" 1 "$(( $(bar "$work/pic-unpack.ppm" 232 146 48) > 0 ))"
expect "payload: picture, bar part to go" 1 "$(( $(bar "$work/pic-unpack.ppm" 44 48 56) > 0 ))"
expect "payload: picture, bar full at the end" $((832 * 26)) "$(bar "$work/pic-done.ppm" 96 196 112)"
expect "payload: picture, text" 1 "$(has_text "$work/pic-unpack.ppm")"

# No loader: the title unpacks by itself and asks to be started again.
kill $loader; wait $loader 2>/dev/null || true; loader=
rm -rf "$title/Grand Theft Auto - San Andreas" "$title/.installer" "$work"/pic-*
out=$("$work/screen" "$title" "$title/dump/disc.iso" 2> "$work/screen2.err")
expect "in title: result restart" 1 "$(tail -1 <<< "$out")"
diff -r "$src" "$title/Grand Theft Auto - San Andreas" > /dev/null && expect "in title: same files" 0 0 \
    || expect "in title: same files" 0 1
expect "in title: picture, bar full at the end" $((832 * 26)) "$(bar "$work/pic-done.ppm" 96 196 112)"

echo "$fails failure(s)"
exit $((fails > 0))
