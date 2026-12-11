#!/usr/bin/env bash
# GTA San Andreas (Xbox recomp) for the PlayStation 5 - upload dist/PPSA99540/ to the console.
#
#   PS5_FTP=ftp://<console>:2120 ps5/tools/deploy.sh [--all]
#
# Uploads the title folder to /data/homebrew/PPSA99540/ over the console's FTP
# server: eboot.bin, code.bin, code.txt and payloads/ always (they change with
# every build), the rest (sce_sys, sce_module, licenses, assets, dump/README.txt)
# with --all or when missing.
# The game's own files go beside them, in "Grand Theft Auto - San Andreas/",
# and are never touched here. Register the folder once (ShadowMountPlus or
# the like), then start the title from the home screen.
#
# SPDX-License-Identifier: MIT
set -euo pipefail
ps5=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
root=$(dirname "$ps5")
[[ -n ${PS5_FTP:-} ]] || { echo "set PS5_FTP, e.g. ftp://192.168.1.20:2120" >&2; exit 2; }
title=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["titleId"])' "$ps5/sce_sys/param.json")
app="$root/dist/$title"
[[ -f $app/eboot.bin ]] || { echo "no $app/eboot.bin: run ps5/tools/build.sh" >&2; exit 2; }
dest="${PS5_FTP%/}/data/homebrew/$title"
all=0
[[ ${1:-} == --all ]] && all=1
remote_size() { curl -sS -m 30 -I "$1" 2>/dev/null | awk '/Content-Length/ { print $2 }' | tr -d '\r'; }
cd "$app"
while IFS= read -r -d '' file; do
    file=${file#./}
    url="$dest/$(python3 -c 'import sys, urllib.parse; print(urllib.parse.quote(sys.argv[1]))' "$file")"
    case $file in
    eboot.bin | code.bin | code.txt | payloads/*) ;;
    *) ((all)) || [[ -z $(remote_size "$url") ]] || continue ;;
    esac
    printf 'upload %s\n' "$file"
    curl -sS --ftp-create-dirs -T "$file" "$url" || {
        [[ $file == eboot.bin ]] && echo "eboot.bin refused: is the title running? Close it and deploy again" >&2
        exit 1
    }
    [[ $(remote_size "$url") == "$(stat -c %s "$file")" ]] || { echo "size check failed: $file" >&2; exit 1; }
    # The console starts a title only from an executable eboot.bin, and loads only an
    # executable module (FTP uploads arrive 0666): "error creating new process ...
    # errno=13" in klog otherwise
    case $file in
    eboot.bin | sce_module/*)
        curl -sS -Q "SITE CHMOD 777 /data/homebrew/$title/$file" "${PS5_FTP%/}/" > /dev/null ;;
    esac
# eboot.bin first: the console refuses it while the title runs, and code.bin and
# code.txt must never be newer than the eboot.bin they describe.
done < <(printf './eboot.bin\0'; find . -type f ! -path ./eboot.bin -print0 | sort -z)
echo "==> $title uploaded to ${dest#*://}"
