#!/bin/bash
# Build a new card image using regular files only. No loop devices or mounts.
set -euo pipefail
cd "$(dirname "$0")/../.."
fw=${PI_FIRMWARE:-$HOME/.cache/nativeos/pi4-fw-5ae53961}
out=build/pi
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/boot" "$tmp/boot/overlays"
cp "$fw"/{bcm2711-rpi-4-b.dtb,start4.elf,fixup4.dat,LICENCE.broadcom} "$tmp/boot/"
cp "$fw/overlays/disable-bt.dtbo" "$tmp/boot/overlays/"
cp boot/pi/config.txt "$out/kernel8.img" "$tmp/boot/"
dtc=${DTC_DIR:-$HOME/.cache/nativeos/pi-tools/dtc-1.7.2}
{
    echo "libfdt 1.7.2 (BSD-2-Clause)"
    grep -h 'Copyright' "$dtc"/libfdt/{fdt.c,fdt_ro.c,fdt_addresses.c,*.h} | sort -u
    sed -n '/^Redistribution and use/,$p' "$dtc/BSD-2-Clause"
    sed -n '1,19p' filesystem/fatfs/ff.c
} > "$tmp/boot/NOTICE.TXT"
cp boot/pi/README.md "$tmp/boot/NATIVE.TXT"
mkfs.fat -C -F32 -n NATIVEBOOT "$tmp/boot.fat" 65536 >/dev/null
mcopy -si "$tmp/boot.fat" "$tmp"/boot/* ::/
mkfs.fat -C -F32 -n NATIVEPI "$tmp/data.fat" 131072 >/dev/null
mmd -i "$tmp/data.fat" ::workspace
img="$tmp/NativeOS-Pi4.img"
truncate -s 256M "$img"
sfdisk --quiet "$img" <<EOF
label: dos
start=2048, size=131072, type=c, bootable
start=133120, size=262144, type=c
EOF
printf 'NativeOS Pi v1' | dd of="$img" bs=1 seek=384 conv=notrunc status=none
dd if="$tmp/boot.fat" of="$img" bs=1M seek=1 conv=notrunc,sparse status=none
dd if="$tmp/data.fat" of="$img" bs=1M seek=65 conv=notrunc,sparse status=none
cp --sparse=always "$img" "$out/NativeOS-Pi4.img"
