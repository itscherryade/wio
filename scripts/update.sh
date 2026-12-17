#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Embedded by CMake. The executable path comes from the running process.
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
target=$1
mode=$2
case "$(uname -s)-$(uname -m)" in
    Linux-x86_64) asset=wio-linux-x86_64 ;;
    Linux-aarch64|Linux-arm64) asset=wio-linux-arm64 ;;
    Darwin-arm64) asset=wio-macos-arm64 ;;
    *) echo "Unsupported release platform" >&2; exit 1 ;;
esac
base=https://github.com/itscherryade/wio/releases/latest/download
download() {
    curl -q --proto '=https' --proto-redir '=https' -fsSL --connect-timeout 10 \
        --max-time 120 --retry 2 --max-filesize "$2" "$base/$1"
}
digest() {
    if command -v sha256sum >/dev/null; then
        sha256sum < "$1" | cut -d ' ' -f1
    else
        shasum -a 256 < "$1" | cut -d ' ' -f1
    fi
}
expected=$(download SHA256SUMS.txt 65536 | awk -v name="$asset" 'NF == 2 && $2 == name {print tolower($1)}')
[[ $expected =~ ^[0-9a-f]{64}$ ]] || { echo "Invalid release checksum for $asset" >&2; exit 1; }
current=$(digest "$target")
if [[ $current == "$expected" ]]; then
    echo "wio matches the latest stable release."
    exit 0
fi
if [[ $mode == check ]]; then
    echo "This build differs from the latest stable release. Run wio update to install it."
    exit 0
fi
[[ $mode == install && -f $target && ! -L $target && -O $target ]] ||
    { echo "Run the update as the owner of the executable." >&2; exit 1; }
tmp=$(mktemp -d "$(/usr/bin/dirname "$target")/.wio.XXXXXXXX")
trap 'rm -f -- "$tmp/wio"; rmdir "$tmp"' EXIT
download "$asset" 67108864 > "$tmp/wio"
[[ $(digest "$tmp/wio") == "$expected" ]] || { echo "Checksum mismatch" >&2; exit 1; }
chmod 755 "$tmp/wio"
"$tmp/wio" --version
[[ $(digest "$target") == "$current" ]] || { echo "The installed binary changed. Retry." >&2; exit 1; }
mv -f "$tmp/wio" "$target"
echo "Updated $target. Restart active sessions to use the new build."
