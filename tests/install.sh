#!/usr/bin/env bash
set -euo pipefail
export HOME
HOME=$(mktemp -d)
trap 'rm -rf "$HOME"' EXIT
export SHELL=/bin/bash
export WIO_VERSION=v1.0.0
export BINARY=$1
curl() {
    case "$*" in
        *SHA256SUMS.txt*) printf '%s  %s\n' "$hash" "$asset" > "$tmp/sums" ;;
        *) cp "$BINARY" "$tmp/wio" ;;
    esac
}
export -f curl
export hash
hash=$(shasum -a 256 "$BINARY" | cut -d' ' -f1)
bash install.sh
bash install.sh
cmp "$BINARY" "$HOME/.local/bin/wio"
profile=$HOME/.bashrc
if [[ $(uname -s) == Darwin ]]; then profile=$HOME/.bash_profile; fi
test "$(grep -c 'export PATH=' "$profile")" = 1
hash=bad
if bash install.sh; then exit 1; fi
cmp "$BINARY" "$HOME/.local/bin/wio"
