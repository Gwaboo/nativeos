#!/bin/bash
set -euo pipefail
out=$(realpath "$1")
cd "$(dirname "$0")"
archive=bearssl_0.6+dfsg.1.orig.tar.xz
echo "102a625bd8f6155260867a50c508df8d8c3f796985dd744df1a68e5cd1a79004  $archive" | sha256sum -c -
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
tar xf "$archive" -C "$tmp" --strip-components=1
flags="-Os -U_FORTIFY_SOURCE -fpic -ffreestanding -fno-stack-protector -mno-red-zone -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -DBR_USE_URANDOM=0 -DBR_RDRAND=0 -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_GETENTROPY=0"
make -s -C "$tmp" -j6 lib CFLAGS="$flags"
python3 roots.py >"$tmp/roots.h"
gcc $flags -std=c11 -Wall -Wextra -Werror -I"$tmp" -I"$tmp/inc" -c client.c -o "$out/https.o"
cp "$tmp/build/libbearssl.a" "$out/"
