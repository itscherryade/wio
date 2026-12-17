#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
dir=$(mktemp -d)
trap 'rm -rf -- "$dir"' EXIT
target="$dir/wio test"
export fixture=$1
export hash
hash=$(shasum -a 256 < "$fixture" | cut -d' ' -f1)
curl() {
    case "$*" in
        *latest/download/SHA256SUMS.txt) printf '%s  %s\n' "$hash" "$asset" ;;
        *latest/download/wio-*) cat "$fixture" ;;
        *) return 1 ;;
    esac
}
export -f curl
printf 'old' > "$target"
bash scripts/update.sh "$target" check | grep -q 'differs'
test "$(cat "$target")" = old
if hash=bad bash scripts/update.sh "$target" install; then exit 1; fi
if hash=$(printf '%064d' 0) bash scripts/update.sh "$target" install; then exit 1; fi
test "$(cat "$target")" = old
bash scripts/update.sh "$target" install
cmp "$target" "$fixture"
bash scripts/update.sh "$target" install | grep -q 'matches'
if "$fixture" update --invalid; then exit 1; fi
