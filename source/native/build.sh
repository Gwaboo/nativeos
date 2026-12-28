#!/bin/bash
set -eu
cd "$(dirname "$0")"
P=${EFI_PREFIX:-/usr}
I="$P/include/efi"
L="$P/lib"
D="${BUILD_DIR:-build}"
mkdir -p "$D"
bash version.sh "$D"
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$PWD/build/cargo}"
export RUSTFLAGS="-Cno-redzone=y -Crelocation-model=pic -Cforce-frame-pointers=y"
cargo build --manifest-path services/console/Cargo.toml --locked --release
gcc -mno-red-zone -fpic -ffreestanding -O2 -c core/runtime.c -o "$D/runtime.o"
bash filesystem/ntfs/build.sh "$D/nt.o"
for unit in filesystem/fatfs/ff filesystem/workspace; do
  gcc -mno-red-zone -fpic -ffreestanding -fno-stack-protector -O2 -c "$unit.c" -o "$D/${unit##*/}.o"
done
gcc -m32 -march=i686 -Os -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
  -fno-asynchronous-unwind-tables -mno-sse -mno-mmx -msoft-float -Wall -Werror \
  -c core/cpu/worker.c -o "$D/worker.o"
ld -m elf_i386 -T core/cpu/worker.ld "$D/worker.o" -o "$D/worker.bin"
gcc -DWORKER_PATH="\"$D/worker.bin\"" -c core/cpu/speed.S -o "$D/speed.o"
gcc -c core/interrupts/irq.S -o "$D/irq.o"
gcc -c boot/stack.S -o "$D/stack.o"
name=native
gcc -I. -I"$D" -I"$I" -I"$I/x86_64" -DGNU_EFI_USE_MS_ABI -ffreestanding -fpic -fshort-wchar \
  -fno-stack-protector -fno-stack-check -mno-red-zone -maccumulate-outgoing-args \
  -Wall -Wextra -Werror -O3 -g -c "$name.c" -o "$D/$name.o"
ld -nostdlib -znocombreloc -T "$L/elf_x86_64_efi.lds" -shared -Bsymbolic \
  --no-undefined --wrap=memcpy "$L/crt0-efi-x86_64.o" "$D/$name.o" "$D/runtime.o" "$D/stack.o" "$D/speed.o" "$D/irq.o" "$D/ff.o" "$D/workspace.o" "$D/nt.o" "$CARGO_TARGET_DIR/release/liblabconsole.a" -L"$L" -lefi -lgnuefi -o "$D/$name.so"
objcopy -j .text -j .sdata -j .data -j .dynamic -j .dynsym -j .rel -j .rela -j .reloc \
  -j .rodata -j .dynstr --output-target=efi-app-x86_64 "$D/$name.so" "$D/$name.efi"
file "$D/$name.efi"
