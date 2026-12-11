#!/usr/bin/env bash
# GTA San Andreas (Xbox recomp) for the PlayStation 5 - SDL2 at a pinned release, patched for the console.
# Adapted from griches/PS5_Burnout3's ps5/tools/setup-sdl.sh (MIT).
#
#   ps5/tools/setup-sdl.sh     fetch it into $deps/.deps/SDL2 (once a release), print the path
#
# ps5/patches/sdl.patch registers the console's video, audio and joystick
# drivers, which live in ps5/sdl/, and builds them when the toolchain says PS5.
# SPDX-License-Identifier: MIT
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/deps.sh"
sdl="$cache/SDL2"
tag=release-2.32.10
patch="$ps5/patches/sdl.patch"
stamp="$tag $(sha256sum "$patch" | cut -d' ' -f1)"
if [[ ! -f $sdl/.ps5-sdl || $(<"$sdl/.ps5-sdl") != "$stamp" ]]; then
    {
        if [[ ! -d $sdl/.git ]]; then
            git clone -q --depth 1 -b "$tag" https://github.com/libsdl-org/SDL.git "$sdl"
        elif [[ $(git -C "$sdl" describe --tags --exact-match 2>/dev/null) != "$tag" ]]; then
            git -C "$sdl" fetch -q --depth 1 origin "refs/tags/$tag:refs/tags/$tag"
            git -C "$sdl" checkout -q -f "$tag"
        fi
        git -C "$sdl" checkout -q -f HEAD -- .
        git -C "$sdl" apply --whitespace=nowarn "$patch"
    } >&2
    echo "$stamp" > "$sdl/.ps5-sdl"
fi
echo "$sdl"
