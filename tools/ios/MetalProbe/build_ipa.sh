#!/bin/bash
# Build an UNSIGNED VotVMetalProbe.ipa on macOS (Xcode command line tools). Sideload with Feather,
# which signs it. Third-party sources are fetched at pinned tags; no game data is involved.
#
#   tools/ios/MetalProbe/build_ipa.sh <out_dir>
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:?usage: build_ipa.sh <out_dir>}"
mkdir -p "$out"
out="$(cd "$out" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# SPIRV-Cross vulkan-sdk-1.3.296.0: older tags (2021-01-15) drop gl_Position from 188 VotV vertex shaders.
git clone -q --depth 1 --branch vulkan-sdk-1.3.296.0 https://github.com/KhronosGroup/SPIRV-Cross.git "$work/SPIRV-Cross"
git clone -q --depth 1 --branch v1.10.0 https://github.com/lz4/lz4.git "$work/lz4"

sdk="$(xcrun --sdk iphoneos --show-sdk-path)"
flags=(-arch arm64 -isysroot "$sdk" -miphoneos-version-min=14.0 -O2 -I"$work/SPIRV-Cross" -I"$work/lz4/lib")
x="$work/SPIRV-Cross"
objs=()
pids=()
for f in "$x/spirv_cross.cpp" "$x/spirv_parser.cpp" "$x/spirv_cross_parsed_ir.cpp" "$x/spirv_cfg.cpp" \
         "$x/spirv_glsl.cpp" "$x/spirv_msl.cpp" "$here/probe_core.cpp"; do
  o="$work/$(basename "$f").o"
  xcrun --sdk iphoneos clang++ -std=c++17 "${flags[@]}" -c "$f" -o "$o" &
  pids+=($!)
  objs+=("$o")
done
xcrun --sdk iphoneos clang -std=c99 "${flags[@]}" -c "$work/lz4/lib/lz4.c" -o "$work/lz4.o" &
pids+=($!)
objs+=("$work/lz4.o")
xcrun --sdk iphoneos clang++ -std=c++17 -fobjc-arc "${flags[@]}" -c "$here/main.mm" -o "$work/main.o" &
pids+=($!)
objs+=("$work/main.o")
for p in "${pids[@]}"; do wait "$p"; done

app="$work/Payload/VotVMetalProbe.app"
mkdir -p "$app/Licenses"
xcrun --sdk iphoneos clang++ "${flags[@]}" "${objs[@]}" -o "$app/VotVMetalProbe" \
  -framework UIKit -framework Foundation -framework Metal -framework UniformTypeIdentifiers
plutil -convert binary1 -o "$app/Info.plist" "$here/Resources/Info.plist"
cp "$x/LICENSE" "$app/Licenses/SPIRV-Cross-LICENSE.txt"
cp "$work/lz4/lib/LICENSE" "$app/Licenses/lz4-LICENSE.txt"
(cd "$work" && zip -qry "$out/VotVMetalProbe-unsigned.ipa" Payload)
echo "built $out/VotVMetalProbe-unsigned.ipa"
