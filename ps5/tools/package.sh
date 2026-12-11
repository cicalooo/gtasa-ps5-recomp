#!/usr/bin/env bash
# GTA San Andreas (Xbox recomp) for the PlayStation 5 - the release archive.
#
#   ps5/tools/package.sh VERSION      -> release/gtasa-ps5-VERSION.elf (the release),
#                                        release/PPSA99540-VERSION.zip, and their .sha256
#
# Packs the title folder ps5/tools/build.sh made (dist/PPSA99540) as players
# install it: the title, the installer payload, the licences, the port's own
# art, an empty dump/ with its README. The release is one payload that
# carries that folder and installs it (ps5/payload/bundle, its archive made
# by make_bundle.py); the zip is the same folder, to copy by hand. Never anything a test console leaves in
# a title folder (env.txt, args.txt, userdata/, cache/, mods/, the installed
# game, the installer's job files) and never a game file: dump/ is emptied but
# for its README, and the archive is checked for any .xbe, .iso or .xiso.
#
# SPDX-License-Identifier: MIT
set -euo pipefail
version=${1:?usage: package.sh VERSION (e.g. 0.1.0)}
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+([-.][0-9A-Za-z.]+)?$ ]] || { echo "package.sh: version like 0.1.0" >&2; exit 2; }
ps5=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
root=$(dirname "$ps5")
title_id=$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1]))["titleId"])' "$ps5/sce_sys/param.json")
app=$root/dist/$title_id
for need in eboot.bin code.bin code.txt sce_sys/param.json sce_sys/icon0.png sce_module/libc.prx \
        payloads/gtasa-installer.elf dump/README.txt licenses/SOURCE.txt; do
    [[ -f $app/$need ]] || { echo "package.sh: $app/$need missing: run ps5/tools/build.sh" >&2; exit 2; }
done
[[ $app/eboot.bin -nt $ps5/payload/installer/installer.c ]] || echo "package.sh: note: eboot.bin is older than the installer's source" >&2

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
out=$stage/$title_id
mkdir -p "$out"
for item in eboot.bin code.bin code.txt sce_sys sce_module payloads licenses assets; do
    cp -R "$app/$item" "$out/$item"
done
mkdir -p "$out/dump" "$out/mods"
cp "$ps5/package/dump/README.txt" "$out/dump/README.txt"
cp "$root/README.md" "$out/README.md"
cp "$root/LICENSE" "$out/licenses/gtasa-ps5-recomp-LICENSE.txt"
printf '%s\n' "$version" > "$out/VERSION.txt"
chmod 755 "$out/eboot.bin" "$out/sce_module/libc.prx" "$out/payloads/gtasa-installer.elf"

if find "$out" -iname '*.xbe' -o -iname '*.iso' -o -iname '*.xiso' -o -name env.txt -o -name args.txt | grep -q .; then
    echo "package.sh: a game or test file got into the archive" >&2
    exit 1
fi
mkdir -p "$root/release"
sdk=$(bash "$ps5/tools/setup-sdk.sh")
python3 -I "$ps5/tools/make_bundle.py" "$out" "$stage/bundle.bin" --version "$version" | tail -n 1
make -s -C "$ps5/payload/bundle" PS5_PAYLOAD_SDK="$sdk" BUNDLE="$stage/bundle.bin" OUT="$stage/elf"
elf_path=$root/release/gtasa-ps5-$version.elf
cp "$stage/elf/gtasa-ps5.elf" "$elf_path"
(cd "$root/release" && sha256sum "$(basename "$elf_path")" > "$(basename "$elf_path").sha256")
printf '==> %s (%s bytes)\n' "$elf_path" "$(stat -c %s "$elf_path")"
zip_path=$root/release/$title_id-$version.zip
rm -f "$zip_path"
(cd "$stage" && zip -q -r -9 -X "$zip_path" "$title_id")
(cd "$root/release" && sha256sum "$(basename "$zip_path")" > "$(basename "$zip_path").sha256")
printf '==> %s (%s bytes)\n' "$zip_path" "$(stat -c %s "$zip_path")"
(cd "$stage" && find "$title_id" -maxdepth 2 | sort | sed 's/^/    /')
