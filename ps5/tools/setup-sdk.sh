#!/usr/bin/env bash
# GTA San Andreas (Xbox recomp) for the PlayStation 5 - the payload SDK at a pinned revision.
# Adapted from griches/PS5_Burnout3's ps5/tools/setup-sdk.sh (MIT).
#
#   ps5/tools/setup-sdk.sh     install it into $deps/.deps/native/ps5-payload-sdk (once a revision), print the path
#
# The SDK is mihawk-99/PS5_PayloadSDK: the upstream v0.42 release with the PS5
# platform layer (libps5platform.a, include/ps5platform) installed over it,
# exported at the pinned revision with git archive.
# SPDX-License-Identifier: MIT
set -euo pipefail
source "$(dirname -- "${BASH_SOURCE[0]}")/deps.sh"
sdk="$cache/native/ps5-payload-sdk"
sdk_fork="${PS5_PAYLOAD_SDK_FORK:-$deps/PS5_PayloadSDK}"
# 611893f: the platform layer's /data through the Lapy daemon; newer than 6b63a2a (ps5_localeconv)
sdk_revision=611893fc25ef3e138f5bc2c90d829d8b58174cd2
if [[ ! -f $sdk/.ps5-sdk-revision || $(<"$sdk/.ps5-sdk-revision") != "$sdk_revision" ]]; then
    git -C "$sdk_fork" cat-file -e "$sdk_revision^{commit}" 2>/dev/null || {
        echo "the payload SDK fork at $sdk_fork does not have $sdk_revision" >&2
        exit 2
    }
    mkdir -p "$cache/native"
    sdk_tree=$(mktemp -d)
    git -C "$sdk_fork" archive "$sdk_revision" | tar -x -C "$sdk_tree"
    bash "$sdk_tree/platform/tools/setup-sdk.sh" "$sdk" "$sdk_revision" "$cache/native" >&2
    rm -rf -- "$sdk_tree"
fi
[[ -x $sdk/bin/prospero-lld && -d $sdk/target/include ]] || { echo "the pinned PS5 payload SDK is incomplete" >&2; exit 2; }
echo "$sdk"
