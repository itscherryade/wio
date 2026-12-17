#!/usr/bin/env bash
set -euo pipefail
bash tests/update.sh "$1"
export HOME
HOME=$(mktemp -d)
trap 'rm -rf "$HOME"' EXIT
export SHELL=/bin/bash
(
    uname() { if [[ $1 == -s ]]; then echo Darwin; else echo x86_64; fi; }
    export -f uname
    if bash install.sh 2>"$HOME/error"; then exit 1; fi
    grep -q 'requires Apple silicon' "$HOME/error"
    test ! -e "$HOME/.local"
)
unset WIO_VERSION
export expected_url=https://github.com/itscherryade/wio/releases/latest/download
export BINARY=$1
curl() {
    case "$*" in
        *"$expected_url/"*) ;;
        *) echo "Unexpected release URL" >&2; return 1 ;;
    esac
    printf "%s" "${http_status:-200}"
    case "$*" in
        *SHA256SUMS.txt*) printf '%s  %s\n' "$hash" "$asset" > "$tmp/sums" ;;
        *) cp "$BINARY" "$tmp/wio" ;;
    esac
}
export -f curl
export hash
hash=$(shasum -a 256 "$BINARY" | cut -d' ' -f1)
# Exercise the pipe used by the one-line install command and then a pinned upgrade.
cat install.sh | bash
export WIO_VERSION=v1.0.0
export expected_url=https://github.com/itscherryade/wio/releases/download/$WIO_VERSION
bash install.sh
cmp "$BINARY" "$HOME/.local/bin/wio"
profile=$HOME/.bashrc
if [[ $(uname -s) == Darwin ]]; then profile=$HOME/.bash_profile; fi
test "$(grep -c 'export PATH=' "$profile")" = 1
if http_status=404 bash install.sh; then exit 1; fi
unset WIO_VERSION
export expected_url=https://github.com/itscherryade/wio/releases/latest/download
if http_status=404 bash install.sh; then exit 1; fi
if http_status=500 bash install.sh; then exit 1; fi
hash=$(printf '%064d' 0)
if bash install.sh; then exit 1; fi
cmp "$BINARY" "$HOME/.local/bin/wio"

# Start the installed host and both clients by name in the updated environment.
source "$profile"
test "$(command -v wio)" = "$HOME/.local/bin/wio"
python3 tests/posix.py wio
