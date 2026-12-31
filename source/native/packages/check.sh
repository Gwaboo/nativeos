#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
bash apps/build.sh "$tmp"
bash network/https/build.sh "$tmp" --store
python3 -B packages/test_catalog.py "$tmp"
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$PWD/build/cargo}"
cargo build --manifest-path services/console/Cargo.toml --release --locked
gcc -I. -I"$tmp" -std=c11 -DNATIVE_STORE_TEST -Wall -Wextra -Werror -Wno-unused-function \
    -fsanitize=address,undefined -fno-omit-frame-pointer -ffunction-sections -fdata-sections \
    -O2 -no-pie -Wl,--gc-sections tests/network/store.c "$CARGO_TARGET_DIR/release/liblabconsole.a" \
    "$tmp/digest.o" "$tmp/libbearssl.a" -o "$tmp/store"
(cd "$tmp" && ./store)
