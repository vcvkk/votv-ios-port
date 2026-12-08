#!/bin/bash
# Zip the Theos-built app into an unsigned-for-distribution .ipa (ldid fake signature only; Feather re-signs).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:?usage: make_ipa.sh <out_dir>}"
mkdir -p "$out"; out="$(cd "$out" && pwd)"
app="$(find "$here/.theos/obj" -maxdepth 3 -name 'VotVMetalProbe.app' -type d | head -1)"
test -n "$app" || { echo "VotVMetalProbe.app not found; run make first"; exit 1; }
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
mkdir -p "$work/Payload"
cp -R "$app" "$work/Payload/"
# make (without stage/package) leaves Resources/ out of the bundle and puts the dSYM inside it.
cp -R "$here/Resources/." "$work/Payload/VotVMetalProbe.app/"
rm -rf "$work/Payload/VotVMetalProbe.app/"*.dSYM
mkdir -p "$work/Payload/VotVMetalProbe.app/Licenses"
cp "$here/deps/SPIRV-Cross/LICENSE" "$work/Payload/VotVMetalProbe.app/Licenses/SPIRV-Cross-LICENSE.txt"
cp "$here/deps/lz4/lib/LICENSE" "$work/Payload/VotVMetalProbe.app/Licenses/lz4-LICENSE.txt"
test -f "$work/Payload/VotVMetalProbe.app/Info.plist"
(cd "$work" && zip -qry "$out/VotVMetalProbe-unsigned.ipa" Payload)
echo "built $out/VotVMetalProbe-unsigned.ipa"
