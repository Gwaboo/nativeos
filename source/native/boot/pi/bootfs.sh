# Populate an existing FAT image. The Pi boot tree is identical on a
# dedicated card and the PC ISO's ESP. Only a card opts into persistence.
pi_bootfs() (
    set -euo pipefail
    local fat=$1 out=$2 mode=$3 tmp dtc fw
    fw=${PI_FIRMWARE:-$HOME/.cache/nativeos/pi4-fw-5ae53961}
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
    printf 'native.workspace=%s\n' "$mode" > "$tmp/boot/cmdline.txt"
    mcopy -si "$fat" "$tmp"/boot/* ::/
)
