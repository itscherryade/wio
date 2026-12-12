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
    x86_64) arch=x86_64 ;;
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
trap 'rm -f "$tmp/wio" "$tmp/sums"; rmdir "$tmp"' EXIT
fetch() {
    curl --proto '=https' --proto-redir '=https' -fsSL --retry 2 "$base/$1" -o "$tmp/$2" ||
        { echo "No download available at $base/$1. Check the release and network." >&2; exit 1; }
}
fetch SHA256SUMS.txt sums
fetch "$asset" wio
expected=$(awk -v name="$asset" '$2 == name {print tolower($1)}' "$tmp/sums")
if command -v sha256sum >/dev/null; then
    actual=$(sha256sum < "$tmp/wio")
else
    actual=$(shasum -a 256 < "$tmp/wio")
fi
[[ "$expected" == "${actual%% *}" ]] || { echo "Checksum mismatch" >&2; exit 1; }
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
