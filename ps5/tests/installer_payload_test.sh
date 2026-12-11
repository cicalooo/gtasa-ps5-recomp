#!/usr/bin/env bash
# Host test of the installer payload (ps5/payload/installer/installer.c): the
# job, the status file, a stop, and the start-again handshake, against a
# made-up title folder.
#   ps5/tests/installer_payload_test.sh "/path/to/your dump"
# Needs your own disc's default.xbe (copied into a scratch folder only).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
dump=${1:?usage: installer_payload_test.sh DUMP_DIR (holding default.xbe)}
work=$(mktemp -d)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$work"' EXIT
cc -std=c11 -D_DEFAULT_SOURCE -O2 -Wall -Wextra -Werror -I"$here/../src" -I"$here/../payload/common" \
    "$here/../payload/installer/installer.c" "$here/../src/install.c" "$here/../payload/common/launch.c" \
    -o "$work/payload"
fails=0
expect() {  # expect WHAT WANT GOT
    if [[ $2 == "$3" ]]; then echo "ok   $1"; else echo "FAIL $1: want $2, got $3"; fails=$((fails + 1)); fi
}
field() { sed -n "s/^$2=//p" "$1/.installer/status.txt" 2>/dev/null; }

src=$work/disc
mkdir -p "$src/data/maps" "$src/models" "$src/audio"
cp "$dump/default.xbe" "$src/"
for n in 1 2048 1048577 3000001; do head -c $n /dev/urandom > "$src/models/f$n.bin"; done
for i in $(seq 1 60); do echo "file $i" > "$src/data/maps/m$i.ipl"; done
head -c 40000000 /dev/urandom > "$src/audio/big.bin"     # long enough to stop half way

title=$work/homebrew/PPSA99540
mkdir -p "$title/dump" "$title/.installer"
python3 -I "$here/make_xiso.py" "$src" "$title/dump/disc.iso"
job() {  # job TOKEN RELAUNCH
    printf 'token=%s\nimage=dump/disc.iso\ngame=Grand Theft Auto - San Andreas\nrelaunch=%s\n' "$1" "$2" \
        > "$title/.installer/job.txt"
}
export GTASA_INSTALLER_ROOTS=$work/nowhere:$work/homebrew

# No job: refuses.
mkdir -p "$work/nowhere"
rm -f "$title/.installer/job.txt"
"$work/payload" > /dev/null && expect "no job: refused" 1 0 || expect "no job: refused" 1 1

# A stop half way: nothing left behind.
job 111 ""
GTASA_INSTALLER_SLOW_MS=20 "$work/payload" > "$work/out1" 2>&1 &
pid=$!
for _ in $(seq 1 100); do [[ $(field "$title" state) == unpacking ]] && break; sleep 0.05; done
touch "$title/.installer/cancel"
wait $pid && expect "stop: exit" 1 0 || expect "stop: exit" 1 1
expect "stop: state" stopped "$(field "$title" state)"
[[ ! -e "$title/Grand Theft Auto - San Andreas" && ! -e "$title/Grand Theft Auto - San Andreas.partial" ]] \
    && expect "stop: nothing left" 0 0 || expect "stop: nothing left" 0 1
[[ ! -e $title/.installer/cancel && ! -e $title/.installer/job.taken ]] \
    && expect "stop: job files cleared" 0 0 || expect "stop: job files cleared" 0 1

# The whole install, then the title asks to be started again.
job 222 PPSA99540
"$work/payload" > "$work/out2" 2>&1 &
pid=$!
for _ in $(seq 1 600); do [[ $(field "$title" state) == done ]] && break; sleep 0.05; done
expect "install: state" done "$(field "$title" state)"
expect "install: token" 222 "$(field "$title" token)"
total=$(field "$title" bytes); expect "install: bytes all" "${total#*/}" "${total%/*}"
diff -r "$src" "$title/Grand Theft Auto - San Andreas" > /dev/null && expect "install: same files" 0 0 \
    || expect "install: same files" 0 1
touch "$title/.installer/relaunch"
wait $pid && expect "install: exit" 0 0 || expect "install: exit" 0 1
expect "install: started again" PPSA99540 "$(cat "$title/.installer/launched" 2>/dev/null)"
grep -q "installed:" "$title/.installer/installer.log" && expect "install: logged" 0 0 || expect "install: logged" 0 1

# Another build's image: failed with a reason, nothing written.
rm -rf "$title/Grand Theft Auto - San Andreas" "$title/.installer/launched"
cp -r "$src" "$work/bad"
off=$(python3 -I -c 'import struct,sys; x=open(sys.argv[1],"rb").read(); b=struct.unpack_from("<I",x,0x104)[0]; h=struct.unpack_from("<I",x,0x120)[0]-b; print(struct.unpack_from("<I",x,h+12)[0]+100)' "$work/bad/default.xbe")
printf '\x90' | dd of="$work/bad/default.xbe" bs=1 seek="$off" conv=notrunc status=none
python3 -I "$here/make_xiso.py" "$work/bad" "$title/dump/disc.iso"
job 333 PPSA99540
"$work/payload" > "$work/out3" 2>&1 && expect "other build: exit" 1 0 || expect "other build: exit" 1 1
expect "other build: state" failed "$(field "$title" state)"
grep -q "not the USA Xbox release" <<< "$(field "$title" message)" && expect "other build: told why" 0 0 \
    || expect "other build: told why" 0 1
[[ ! -e "$title/Grand Theft Auto - San Andreas" && ! -e $title/.installer/launched ]] \
    && expect "other build: nothing written, not started" 0 0 || expect "other build: nothing written, not started" 0 1

echo "$fails failure(s)"
exit $((fails > 0))
