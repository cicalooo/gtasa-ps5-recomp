#!/usr/bin/env bash
# Host test of the bundle payload (ps5/payload/bundle): the title written and
# kept, the game installed from files or an image (moved, or copied from
# another drive), ShadowMountPlus asked to scan, the wait for the home screen,
# the start, and what it refuses.
#   ps5/tests/bundle_test.sh "/path/to/your dump"
# Needs your own disc's default.xbe (copied into a scratch folder only). The
# copy from another drive is tested when BUNDLE_TEST_OTHER_FS (default: the
# repository's build/ folder) is on another file system than the temp folder.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
dump=${1:?usage: bundle_test.sh DUMP_DIR (holding default.xbe)}
work=$(mktemp -d)
other=
cleanup() {
    kill $(jobs -p) 2>/dev/null || true
    rm -rf "$work"
    [[ -n $other ]] && rm -rf "$other"
}
trap cleanup EXIT
fails=0
expect() {  # expect WHAT WANT GOT
    if [[ $2 == "$3" ]]; then echo "ok   $1"; else echo "FAIL $1: want $2, got $3"; fails=$((fails + 1)); fi
}
yes_no() { "$@" && echo yes || echo no; }

# A made-up title folder: code.bin is a slice of eboot.bin, as in the real one.
title_src=$work/title-src
make_title() {  # make_title SEED
    rm -rf "$title_src"
    mkdir -p "$title_src/sce_sys" "$title_src/sce_module" "$title_src/payloads" "$title_src/dump" \
        "$title_src/mods" "$title_src/licenses"
    python3 -I - "$title_src" "$1" <<'EOF'
import random, sys
d, seed = sys.argv[1], int(sys.argv[2])
r = random.Random(seed)
eboot = bytes(r.randrange(8) for _ in range(3_000_000))
open(d + '/eboot.bin', 'wb').write(eboot)
open(d + '/code.bin', 'wb').write(eboot[61712:61712 + 1_500_000])
open(d + '/sce_sys/param.json', 'w').write('{"titleId": "PPSA99540", "seed": %d}\n' % seed)
open(d + '/sce_module/libc.prx', 'wb').write(r.randbytes(20000))
open(d + '/payloads/gtasa-installer.elf', 'wb').write(r.randbytes(5000))
open(d + '/dump/README.txt', 'w').write('Put your game here.\n')
open(d + '/licenses/SOURCE.txt', 'w').write('seed %d\n' % seed)
EOF
}
build() {  # build OUT_ELF
    python3 -I "$repo/ps5/tools/make_bundle.py" "$title_src" "$work/bundle.bin" --version 9.9.$RANDOM > /dev/null
    cc -c -DBUNDLE_FILE="\"$work/bundle.bin\"" -o "$work/bundle_data.o" "$repo/ps5/payload/bundle/bundle_data.S"
    cc -std=c11 -D_DEFAULT_SOURCE -O2 -Wall -Wextra -Werror -I"$repo/ps5/src" -I"$repo/ps5/payload/common" \
        "$repo/ps5/payload/bundle/bundle.c" "$repo/ps5/payload/bundle/inflate.c" "$repo/ps5/src/install.c" \
        "$repo/ps5/payload/common/launch.c" "$work/bundle_data.o" -o "$1"
}
same_tree() {  # same_tree A B: every file of A in B, the same
    (cd "$1" && find . -type f) | while read -r f; do cmp -s "$1/$f" "$2/$f" || { echo "differs: $f" >&2; return 1; }; done
}

# The disc: your default.xbe and some made-up files.
disc=$work/disc
mkdir -p "$disc/data/maps" "$disc/models" "$disc/audio"
cp "$dump/default.xbe" "$disc/"
for n in 1 2048 1048577 3000001; do head -c $n /dev/urandom > "$disc/models/f$n.bin"; done
for i in $(seq 1 30); do echo "file $i" > "$disc/data/maps/m$i.ipl"; done
python3 -I "$here/make_xiso.py" "$disc" "$work/disc.iso" > /dev/null

# ShadowMountPlus's API, as far as the payload uses it: answers and remembers.
cat > "$work/smp.py" <<'EOF'
import http.server, sys
log, portfile = sys.argv[1], sys.argv[2]
class H(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        body = self.rfile.read(int(self.headers.get('Content-Length', 0)))
        open(log, 'a').write('%s %s %s\n' % (self.command, self.path, body.decode()))
        self.send_response(200); self.send_header('Content-Type', 'application/json'); self.end_headers()
        self.wfile.write(b'{"status":0}')
    def log_message(self, *a): pass
s = http.server.HTTPServer(('127.0.0.1', 0), H)
open(portfile, 'w').write(str(s.server_address[1]))
s.serve_forever()
EOF
python3 -I "$work/smp.py" "$work/smp.log" "$work/smp.port" &
for _ in $(seq 1 50); do [[ -s $work/smp.port ]] && break; sleep 0.1; done

roots=$work/homebrew
title=$roots/PPSA99540
game="$title/Grand Theft Auto - San Andreas"
appdb=$work/appdb
gtasa=$work/data-gtasa
export GTASA_BUNDLE_ROOTS=$roots:$work/nowhere GTASA_BUNDLE_SOURCES=$gtasa GTASA_BUNDLE_APPDB=$appdb
export GTASA_BUNDLE_SCAN_PORT=$(cat "$work/smp.port") GTASA_BUNDLE_WAIT_S=10
mkdir -p "$roots" "$work/nowhere"
launcher() {  # a homebrew launcher that adds the title a second later
    (sleep 1; mkdir -p "$appdb/PPSA99540/sce_sys"; cp "$title/sce_sys/param.json" "$appdb/PPSA99540/sce_sys/") &
}
run() {  # run NAME: the payload, output in $work/NAME.out; its exit code in $work/NAME.code
    local code=0
    "$work/payload" > "$work/$1.out" 2>&1 || code=$?
    echo $code > "$work/$1.code"
}
said() { grep -q -- "$2" "$work/$1.out" && echo yes || echo no; }

make_title 1
build "$work/payload"

# 1. Fresh console: the title written, the game moved from /data/gtasa, the
#    launcher asked to scan, the title started.
mkdir -p "$gtasa"
cp -R "$disc" "$gtasa/San Andreas"
launcher
run fresh
expect "fresh: exit" 0 "$(cat "$work/fresh.code")"
expect "fresh: title written" yes "$(yes_no same_tree "$title_src" "$title")"
expect "fresh: code.bin from the slice" yes "$(yes_no cmp -s "$title_src/code.bin" "$title/code.bin")"
expect "fresh: eboot.bin executable" 777 "$(stat -c %a "$title/eboot.bin")"
expect "fresh: param.json plain" 666 "$(stat -c %a "$title/sce_sys/param.json")"
expect "fresh: empty mods/ made" yes "$(yes_no test -d "$title/mods")"
expect "fresh: game moved in" yes "$(yes_no cmp -s "$disc/models/f3000001.bin" "$game/models/f3000001.bin")"
expect "fresh: source gone (moved)" no "$(yes_no test -e "$gtasa/San Andreas")"
expect "fresh: ShadowMountPlus asked" yes "$(grep -q 'POST /api/v1/scan {"reset_attempts":false}' "$work/smp.log" && echo yes || echo no)"
expect "fresh: waited for the home screen" yes "$(said fresh 'on the home screen after')"
expect "fresh: started" PPSA99540 "$(cat "$title/.installer/launched" 2>/dev/null)"
expect "fresh: log written" yes "$(yes_no grep -q done "$title/.installer/bundle.log")"

# 2. Sent again: nothing rewritten, started.
rm -f "$title/.installer/launched"
touch -d '2001-01-01' "$title/eboot.bin"
run again
expect "again: exit" 0 "$(cat "$work/again.code")"
expect "again: title kept" yes "$(said again 'already in place')"
expect "again: eboot.bin not rewritten" 2001 "$(date -r "$title/eboot.bin" +%Y)"
expect "again: no wait" no "$(said again 'waiting for your homebrew launcher')"
expect "again: started" PPSA99540 "$(cat "$title/.installer/launched" 2>/dev/null)"

# 3. A new version over it: the title replaced, the game, saves and mods kept.
mkdir -p "$title/userdata" "$title/mods/textures"
echo save > "$title/userdata/save.b"
echo mod > "$title/mods/textures/x.png"
echo GTASA_FPS=30 > "$title/env.txt"
make_title 2
build "$work/payload"
run update
expect "update: exit" 0 "$(cat "$work/update.code")"
expect "update: title replaced" yes "$(yes_no same_tree "$title_src" "$title")"
expect "update: game kept" yes "$(yes_no cmp -s "$disc/default.xbe" "$game/default.xbe")"
expect "update: save kept" save "$(cat "$title/userdata/save.b")"
expect "update: mod kept" mod "$(cat "$title/mods/textures/x.png")"
expect "update: env.txt kept" GTASA_FPS=30 "$(cat "$title/env.txt")"
expect "update: no .part left" 0 "$(find "$title" -name '*.part' | wc -l)"

# 4. From an image in /data/gtasa: unpacked, the image kept.
rm -rf "$game"
cp "$work/disc.iso" "$gtasa/San Andreas.iso"
run image
expect "image: exit" 0 "$(cat "$work/image.code")"
expect "image: game unpacked" yes "$(yes_no same_tree "$disc" "$game")"
expect "image: told the progress" yes "$(said image 'installing from San Andreas.iso')"
expect "image: image kept" yes "$(yes_no test -f "$gtasa/San Andreas.iso")"
rm -f "$gtasa/San Andreas.iso"

# 5. Files on another drive: copied in, then removed (not under /mnt/).
other_base=${BUNDLE_TEST_OTHER_FS:-$repo/build}
if [[ -d $other_base && $(stat -c %d "$other_base") != $(stat -c %d "$work") ]]; then
    other=$(mktemp -d -p "$other_base" bundle-test.XXXXXX)
    rm -rf "$game"
    cp -R "$disc" "$other/San Andreas"
    GTASA_BUNDLE_SOURCES=$other run xdev
    expect "other drive: exit" 0 "$(cat "$work/xdev.code")"
    expect "other drive: copied" yes "$(yes_no same_tree "$disc" "$game")"
    expect "other drive: source removed" no "$(yes_no test -e "$other/San Andreas")"
    expect "other drive: no .partial left" no "$(yes_no test -e "$game.partial")"
else
    echo "skip other drive: $other_base is not on another file system"
fi

# 6. No game anywhere: told where to put it, not started.
rm -rf "$game" "$title/.installer/launched"
run nogame
expect "no game: exit" 0 "$(cat "$work/nogame.code")"
expect "no game: told" yes "$(said nogame 'no game found')"
expect "no game: not started" no "$(yes_no test -e "$title/.installer/launched")"

# 7. The wrong game: refused, nothing installed, not started.
mkdir -p "$gtasa/Other"
cp -R "$disc/." "$gtasa/Other/"
printf 'X' | dd of="$gtasa/Other/default.xbe" bs=1 seek=$((0x2000)) conv=notrunc status=none
run wrong
expect "wrong game: exit" 1 "$(cat "$work/wrong.code")"
expect "wrong game: told" yes "$(said wrong 'not the USA Xbox release')"
expect "wrong game: not installed" no "$(yes_no test -e "$game")"
expect "wrong game: left where it was" yes "$(yes_no test -f "$gtasa/Other/default.xbe")"
rm -rf "$gtasa/Other"

# 8. No launcher adds it: told, not started.
cp -R "$disc" "$gtasa/San Andreas"
rm -rf "$appdb"
GTASA_BUNDLE_WAIT_S=2 run nolauncher
expect "no launcher: exit" 0 "$(cat "$work/nolauncher.code")"
expect "no launcher: told" yes "$(said nolauncher 'no homebrew launcher added it')"
expect "no launcher: game installed anyway" yes "$(yes_no test -f "$game/default.xbe")"
expect "no launcher: not started" no "$(yes_no test -e "$title/.installer/launched")"

# 9. Sent twice at once: the second one stops.
GTASA_BUNDLE_WAIT_S=4 "$work/payload" > "$work/first.out" 2>&1 &
first=$!
sleep 1
run second
wait $first || true
expect "twice: second refused" 1 "$(cat "$work/second.code")"
expect "twice: told" yes "$(said second 'already running')"

# 10. A damaged payload: refused before anything.
cp "$work/bundle.bin" "$work/bundle.good"
python3 -I -c 'import sys; b = bytearray(open(sys.argv[1], "rb").read()); b[len(b) // 2] ^= 0xFF; b = b[:-7]; open(sys.argv[1], "wb").write(b)' "$work/bundle.bin"
cc -c -DBUNDLE_FILE="\"$work/bundle.bin\"" -o "$work/bundle_data.o" "$repo/ps5/payload/bundle/bundle_data.S"
cc -std=c11 -D_DEFAULT_SOURCE -O2 -Wall -Wextra -Werror -I"$repo/ps5/src" -I"$repo/ps5/payload/common" \
    "$repo/ps5/payload/bundle/bundle.c" "$repo/ps5/payload/bundle/inflate.c" "$repo/ps5/src/install.c" \
    "$repo/ps5/payload/common/launch.c" "$work/bundle_data.o" -o "$work/payload-bad"
code=0; "$work/payload-bad" > "$work/bad.out" 2>&1 || code=$?
expect "damaged: refused" 1 "$code"
expect "damaged: told" yes "$(said bad 'payload is damaged')"

echo "$fails failure(s)"
exit $((fails > 0))
