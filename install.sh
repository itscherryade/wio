#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
(
set -euo pipefail
case "$(uname -s)" in
    Linux) os=linux ;;
    Darwin) os=macos ;;
    *) echo "Use install.ps1 on Windows." >&2; exit 1 ;;
esac
case "$(uname -m)" in
    x86_64)
        if [[ $os == macos ]]; then
            echo "macOS requires Apple silicon. Use a native ARM64 shell." >&2
            exit 1
        fi
        arch=x86_64 ;;
    arm64|aarch64) arch=arm64 ;;
    *) echo "Unsupported architecture" >&2; exit 1 ;;
esac
asset=wio-$os-$arch
base=https://github.com/itscherryade/wio/releases
if [[ -n "${WIO_VERSION:-}" ]]; then
    [[ "$WIO_VERSION" =~ ^v[0-9]+\.[0-9]+\.[0-9]+(-preview\.[0-9]+)?$ ]] || exit 1
    base=$base/download/$WIO_VERSION
else
    base=$base/latest/download
fi
bin=$HOME/.local/bin
mkdir -p "$bin"
tmp=$(mktemp -d "$bin/.wio.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
download() {
    curl --proto '=https' --proto-redir '=https' -sSL --retry 2 -w '%{http_code}' -o "$tmp/$2" "$1"
}
verify() {
    local actual
    if command -v sha256sum >/dev/null; then
        actual=$(sha256sum < "$tmp/$1")
    else
        actual=$(shasum -a 256 < "$tmp/$1")
    fi
    [[ "$2" == "${actual%% *}" ]] || { echo "Checksum mismatch for $1" >&2; exit 1; }
}

status=$(download "$base/SHA256SUMS.txt" sums)
[[ "$status" == 200 ]] || { echo "Release manifest unavailable (HTTP $status)" >&2; exit 1; }
expected=$(awk -v name="$asset" '$2 == name {print tolower($1)}' "$tmp/sums")
[[ "$expected" =~ ^[0-9a-f]{64}$ ]] || { echo "Missing or invalid checksum for $asset" >&2; exit 1; }
status=$(download "$base/$asset" wio)
[[ "$status" == 200 ]] || { echo "Binary download failed (HTTP $status)" >&2; exit 1; }
verify wio "$expected"
chmod 755 "$tmp/wio"
"$tmp/wio" --version
[[ ! -d "$bin/wio" ]]
mv -f "$tmp/wio" "$bin/wio"
case ":$PATH:" in
    *":$bin:"*) ;;
    *)
        case "${SHELL:-}" in
            */zsh) profile=$HOME/.zshrc ;;
            */bash) profile=$HOME/.bashrc
                if [[ $os == macos ]]; then profile=$HOME/.bash_profile; fi ;;
            *) echo 'Add $HOME/.local/bin to PATH in your shell configuration.'; exit 0 ;;
        esac
        line='export PATH="$HOME/.local/bin:$PATH"'
        grep -Fqx "$line" "$profile" 2>/dev/null || printf '\n%s\n' "$line" >> "$profile"
        echo 'Restart your shell or run export PATH="$HOME/.local/bin:$PATH"'
        ;;
esac
echo "Installed $bin/wio"
)
