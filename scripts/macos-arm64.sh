#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
work=$(mktemp -d)
printf '%s\n' 'ziglang==0.14.1 --hash=sha256:6eb9d4d759b292c83810dbee2e9e8e3fbfbf01d864e6e9811bae711fd74e1c2f' > "$work/tools.txt"
python3 -m pip install --target "$work/tools" --no-deps --only-binary=:all: --require-hashes -r "$work/tools.txt"
zig=$work/tools/ziglang/zig

# Zig ships Darwin headers but omits the serial ioctl definitions.
mkdir -p "$work/include/IOKit/serial"
header=$work/include/IOKit/serial/ioss.h
gh api 'repos/apple-oss-distributions/IOSerialFamily/contents/IOSerialFamily.kmodproj/ioss.h?ref=1c12ee3d9ec665bb53d0151644408d25e54fe012' --jq .content | base64 -d > "$header"
echo "e63d229b8db32523cb6eceaaab12b2b772a3bce90418f3c5d6a3511b25116d6b  $header" | sha256sum -c -
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Generic -DCMAKE_SYSTEM_PROCESSOR=arm64 \
    -DCMAKE_C_COMPILER="$zig;cc;-target;aarch64-macos.15.0" \
    -DCMAKE_C_FLAGS="-I$work/include" -DCMAKE_AR="$zig" \
    -DCMAKE_C_ARCHIVE_CREATE='<CMAKE_AR> ar qc <TARGET> <LINK_FLAGS> <OBJECTS>' \
    -DCMAKE_C_ARCHIVE_FINISH='<CMAKE_AR> ranlib <TARGET>'
cmake --build build --parallel 4
python3 tests/macos_binary.py build/wio
