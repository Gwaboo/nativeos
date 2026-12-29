#!/bin/bash
set -euo pipefail
out=$(realpath "$1")
dir=$(realpath dev/tiny)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"
mkdir sys
for h in stdlib stdio string errno math fcntl setjmp time unistd sys/time sys/mman assert inttypes; do
    touch "$h.h"
done
clang --target=riscv64-unknown-elf -march=rv64im -mabi=lp64 -fno-builtin -ffreestanding -mno-relax \
    -ffunction-sections -fdata-sections -Oz -I. -I"$dir" -I"$dir/vendor" -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable \
    -c "$dir/guest.c" -o guest.o
ld.lld --error-limit=0 -T "$dir/guest.ld" --gc-sections guest.o -o guest.elf
llvm-objcopy -O binary guest.elf tiny.bin
python3 - "$out/tiny.h" <<'PY'
import pathlib,sys
b=pathlib.Path('tiny.bin').read_bytes()
with open(sys.argv[1],'w') as out:
    print('static const unsigned char tiny_compiler[]={', file=out)
    for i in range(0,len(b),24):
        print(','.join(map(str,b[i:i+24]))+',',file=out)
    print('};', file=out)
print('TinyCC RV64IM guest',len(b),'bytes')
PY
