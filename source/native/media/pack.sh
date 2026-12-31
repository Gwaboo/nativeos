#!/bin/bash
# Build a single dual-use UEFI image. Optical and USB boot use the same
# FAT partition. The allowlist deliberately excludes private provisioning.
set -euo pipefail
cd "$(dirname "$0")/.."
export NATIVE_DEBUG_ROOT="${NATIVE_DEBUG_ROOT:-$HOME/.cache/nativeos/alpine}"
if [[ ! -s "$NATIVE_DEBUG_ROOT/packages.txt" || ! -x "$NATIVE_DEBUG_ROOT/usr/sbin/ntfsresize" ]]; then
    echo "Prepare a fresh Install and Debug root with media/debug/deps.sh. Set NATIVE_DEBUG_ROOT to that directory." >&2
    exit 1
fi
out=${BUILD_DIR:-build/portable}
case "$#:${1:-}" in
    0:) BUILD_DIR="$out" bash build.sh --efi-only ;;
    1:--pack-only) ;;
    *) echo "Usage: bash media/pack.sh [--pack-only]" >&2; exit 2 ;;
esac
extra=0
if [[ ${NATIVE_UNIVERSAL:-0} == 1 ]]; then
    loader=${LIMINE_DIR:?Set LIMINE_DIR to the Limine binary distribution}
    if [[ -n ${NATIVE_SB_KEY:-}${NATIVE_SB_CERT:-} ]]; then
        echo "Universal media does not support Secure Boot signing" >&2
        exit 1
    fi
    extra=$(($(stat -c %s "$loader/BOOTIA32.EFI")+$(stat -c %s "$loader/BOOTX64.EFI")))
fi
test -f "$out/native.efi"
test -s packages/seed/native.cat
python3 -B packages/catalog.py verify packages/seed/native.cat
cmp packages/seed/native.cat ../../docs/catalog/native.cat
grep -aq NATIVE01 "$out/native.efi" || { echo 'Expected the portable EFI profile'; exit 1; }
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
# Sign the final PE before generating a release manifest. Never add
# private keys or signing credentials to the ISO staging directory.
if [[ -n ${NATIVE_SB_KEY:-} || -n ${NATIVE_SB_CERT:-} ]]; then
    : "${NATIVE_SB_KEY:?Set both NATIVE_SB_KEY and NATIVE_SB_CERT}"
    : "${NATIVE_SB_CERT:?Set both NATIVE_SB_KEY and NATIVE_SB_CERT}"
    if [[ ${1:-} == --pack-only ]]; then
        sbverify --cert "$NATIVE_SB_CERT" "$out/native.efi"
    else
        sbsign --key "$NATIVE_SB_KEY" --cert "$NATIVE_SB_CERT" --output "$tmp/boot.efi" "$out/native.efi"
        cp "$tmp/boot.efi" "$out/native.efi"
    fi
fi
img="$tmp/esp.img"
mkdir "$tmp/iso"
# Size the shared USB/optical partition from the actual release. With 1 KiB
# clusters, 5 MiB keeps even a wallpaper-free image above the FAT16 minimum.
# Allow 512 KiB for FATs, directories, the catalogue and update record.
wall=${NATIVE_WALLPAPER:-build/Alpine.bgrx}
payload=$(stat -c %s "$out/native.efi")
if [[ -n ${NATIVE_QUZ_FIRMWARE:-} ]]; then
    test "$(sha256sum < "${NATIVE_QUZ_FIRMWARE:-}" | cut -d' ' -f1)" = 9bcef13f878c4d3310281fb155c409a8c0ae236a689fa7c7810bce225c88650d || { echo "Invalid QuZ API 77 firmware" >&2; exit 1; }
    payload=$((payload+1322980))
fi
if [[ -f "$wall" ]]; then
    [[ $(stat -c %s "$wall") == 8294400 ]]
    payload=$((payload+8294400))
fi
# Both media use the same EFI, catalogue and optional wallpaper.
volume(){
    local image=$1 flag=$2 bytes=$3 sectors=2
    local kib=$(((bytes+65535)/65536*64+512))
    while ((kib>=sectors*32000)); do sectors=$((sectors*2)); done
    mkfs.fat -C --invariant -F16 -s "$sectors" -n NATIVELIVE "$image" "$((kib<5120?5120:kib))" >/dev/null
    mmd -i "$image" ::EFI ::EFI/BOOT ::EFI/NativeOS
    mcopy -i "$image" "$out/native.efi" ::EFI/BOOT/BOOTX64.EFI
    mcopy -i "$image" packages/seed/native.cat ::EFI/NativeOS/Native.cat
    printf %s "$flag" > "$tmp/Live.txt"
    mcopy -i "$image" "$tmp/Live.txt" ::EFI/NativeOS/
    if [[ -f "$wall" ]]; then mcopy -i "$image" "$wall" ::EFI/NativeOS/Alpine.bgrx; fi
}
volume "$tmp/guest.img" NATIVEVM "$payload"
if [[ -n ${NATIVE_QUZ_FIRMWARE:-} ]]; then
    mcopy -i "$tmp/guest.img" "$NATIVE_QUZ_FIRMWARE" ::EFI/NativeOS/iwlwifi-QuZ-a0-jf-b0-77.ucode
fi
bash media/debug/build.sh "$tmp/guest.img" "$tmp/Host.efi"
if [[ -n ${NATIVE_SB_KEY:-} ]]; then
    sbsign --key "$NATIVE_SB_KEY" --cert "$NATIVE_SB_CERT" --output "$tmp/signed.efi" "$tmp/Host.efi"
    mv "$tmp/signed.efi" "$tmp/Host.efi"
fi
volume "$img" NATIVE21 "$((payload+extra+$(stat -c %s "$tmp/Host.efi")))"
mcopy -i "$img" "$tmp/Host.efi" ::EFI/NativeOS/
if [[ -n ${NATIVE_UPDATE_MANIFEST:-} ]]; then
    python3 -B media/update.py verify "$out/native.efi" "$NATIVE_UPDATE_MANIFEST"
    mcopy -i "$img" "$NATIVE_UPDATE_MANIFEST" ::EFI/NativeOS/Update.sig
fi
if [[ -n ${NATIVE_QUZ_FIRMWARE:-} ]]; then
    mcopy -i "$img" "$NATIVE_QUZ_FIRMWARE" ::EFI/NativeOS/iwlwifi-QuZ-a0-jf-b0-77.ucode
fi
fsck.fat -n "$img"
cp media/README.md "$tmp/iso/README.TXT"
cp media/updates.md "$tmp/iso/updates.md"
mkdir "$tmp/iso/partition"
cp media/partition/README.md "$tmp/iso/partition/"
mkdir "$tmp/iso/licenses"
cp "$NATIVE_DEBUG_ROOT/packages.txt" "$tmp/iso/licenses/alpine-packages.txt"
cp media/debug/{build.sh,modules.sh,deps.sh,init,wifi,xorg.conf} "$tmp/iso/licenses/"
cp drivers/wifi/quz/LICENCE.iwlwifi_firmware "$tmp/iso/licenses/"
cp network/https/BearSSL-LICENSE.txt "$tmp/iso/licenses/BearSSL.txt"
cp dev/tiny/vendor/COPYING "$tmp/iso/licenses/TinyCC.txt"
# Ship the compiler sources and guest linker scripts with the image.
tar --sort=name --mtime=@0 --owner=0 --group=0 -czf "$tmp/iso/TinyCC-source.tar.gz" \
    dev/examples/{window,edu,pch,sata,pci}.c dev/tiny/vendor \
    dev/tiny/{include/native.h,include/driver.h,config.h,guest.c,guest.ld,nxlink.h,runtime.h,build.sh,pack.py,unpack.h,README.md}
if [[ ${NATIVE_UNIVERSAL:-0} == 1 ]]; then
    source media/universal.sh
    exit
fi
mv "$img" "$tmp/iso/esp.img"
xorriso -as mkisofs -quiet -R -J -V NATIVEOS -o "$tmp/NativeOS.iso" \
  -efi-boot-part --efi-boot-image \
  -e esp.img -no-emul-boot "$tmp/iso"
cp "$tmp/NativeOS.iso" "$out/NativeOS.iso"
(cd "$out" && sha256sum NativeOS.iso native.efi >SHA256SUMS && cat SHA256SUMS)
