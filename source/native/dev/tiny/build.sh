#!/bin/bash
set -euo pipefail
out=$(realpath "$1")
dir=$(realpath dev/tiny)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"
mkdir sys
for h in native driver; do
    python3 -c 'import json,pathlib,sys;print(json.dumps(pathlib.Path(sys.argv[1]).read_text()))' \
        "$dir/include/$h.h" > "$h.inc"
done
for h in stdlib stdio string errno math fcntl setjmp time unistd sys/time sys/mman assert inttypes; do
    touch "$h.h"
done
guest(){
local name=$1 target=$2
clang --target=riscv64-unknown-elf -march=rv64im -mabi=lp64 -fno-builtin -ffreestanding -mno-relax \
    -DTCC_TARGET_"$target"=1 \
    -ffunction-sections -fdata-sections -Oz -I. -I"$dir" -I"$dir/vendor" -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable \
    -c "$dir/guest.c" -o guest.o
ld.lld --error-limit=0 -T "$dir/guest.ld" --gc-sections guest.o -o guest.elf
llvm-objcopy -O binary guest.elf tiny.bin
python3 - "$out/tiny.h" "$name" "$target" <<'PY'
import pathlib,sys
b=pathlib.Path('tiny.bin').read_bytes()
with open(sys.argv[1],'a') as out:
    print('static const unsigned char '+sys.argv[2]+'[]={', file=out)
    for i in range(0,len(b),24):
        print(','.join(map(str,b[i:i+24]))+',',file=out)
    print('};', file=out)
print('TinyCC RV64IM guest targeting',sys.argv[3],len(b),'bytes')
PY
}
: > "$out/tiny.h"
guest tiny_compiler RISCV64
guest tiny_cross X86_64
python3 - "$dir/../examples" >> "$out/tiny.h" <<'PY'
import json,pathlib,sys
examples=pathlib.Path(sys.argv[1])
print('#ifdef NATIVE_X64_WINDOWS')
for name in ('window','edu','pch','sata','pci'):
    symbol='tiny_window_demo' if name=='window' else 'tiny_driver_'+name
    demo=(examples/(name+'.c')).read_text(encoding='ascii')
    print('static const char '+symbol+'[]='+json.dumps(demo)+';')
print('#endif')
PY
