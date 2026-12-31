#!/bin/bash
# Only disposable virtual firmware and virtual drives. No key survives the test.
set -euo pipefail
cd "$(dirname "$0")/.."
umask 077
t=$(mktemp -d)
trap 'rm -rf -- "$t"' EXIT
out=${BUILD_DIR:-build}
efi=${EFI_PREFIX:-/usr}
release="$out/NativeOS.iso"
export TEST_LOADER="$t/fixture.efi"
export OVMF_CODE="${OVMF_SECURE_CODE:-$efi/share/OVMF/OVMF_CODE_4M.secboot.fd}"
unset NATIVE_SB_KEY NATIVE_SB_CERT NATIVE_UPDATE_MANIFEST
openssl req -newkey rsa:2048 -x509 -sha256 -nodes -days 1 -subj '/CN=NativeOS disposable VM/' \
    -keyout "$t/key" -out "$t/cert" 2>"$t/openssl.log"
virt-fw-vars --input "${OVMF_VARS:-$efi/share/OVMF/OVMF_VARS_4M.fd}" --output "$t/vars.fd" \
    --enroll-cert "$t/cert" --no-microsoft --add-db 64503e50-d06b-4819-b578-91d2a102c30e "$t/cert" --secure-boot
export NATIVE_TEST_SECURE=1 OVMF_VARS="$t/vars.fd"
cat >"$t/fixture.c" <<'EOF'
#include <efi.h>
#include <efilib.h>
EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *sys){
    InitializeLib(image,sys);
    Print(L"NativeOS loader fixture ran\r\n");
    return EFI_SUCCESS;
}
EOF
gcc -I"$efi/include/efi" -I"$efi/include/efi/x86_64" -DGNU_EFI_USE_MS_ABI \
    -fshort-wchar -fpic -ffreestanding -fno-stack-protector -mno-red-zone -maccumulate-outgoing-args \
    -c "$t/fixture.c" -o "$t/fixture.o"
ld -nostdlib -znocombreloc -T "$efi/lib/elf_x86_64_efi.lds" -shared -Bsymbolic \
    "$efi/lib/crt0-efi-x86_64.o" "$t/fixture.o" -L"$efi/lib" -lefi -lgnuefi -o "$t/fixture.so"
objcopy --strip-all -j .text -j .sdata -j .data -j .dynamic -j .dynsym -j .rel -j .rela -j .reloc \
    -j .rodata -j .dynstr --output-target=efi-app-x86_64 "$t/fixture.so" "$t/fixture.raw"
sbsign --key "$t/key" --cert "$t/cert" --output "$TEST_LOADER" "$t/fixture.raw"
mkdir -p "$t/signed"
sbsign --key "$t/key" --cert "$t/cert" --output "$t/signed/native.efi" "$out/native.efi"
# Test the standalone EFI loader on a disposable USB volume. The public
# hybrid ISO always uses the unsigned Limine boot path.
export NATIVE_DEBUG_ROOT="${NATIVE_DEBUG_ROOT:-$HOME/.cache/nativeos/alpine}"
tmp=$t
out="$t/signed"
source media/efi-volume.sh
sbsign --key "$t/key" --cert "$t/cert" --output "$out/Host.efi" "$t/Host.efi"
export TEST_USB="$t/fixture.img"
volume "$TEST_USB" NATIVE21 "$((payload+$(stat -c %s "$out/Host.efi")))" ::EFI/BOOT/BOOTX64.EFI
mcopy -i "$TEST_USB" "$out/Host.efi" ::EFI/NativeOS/
python3 -Bu media/check-boot.py "$release" "$@"
