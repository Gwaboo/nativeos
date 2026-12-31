#!/bin/bash
# x64 host for the shared installer and optional Debug VM.
set -euo pipefail
base=$(realpath "${NATIVE_DEBUG_ROOT:?Run media/debug/deps.sh first}")
here=$(realpath "$(dirname "$0")")
iso=$(realpath "$1")
system=$(realpath "$2")
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
fs=$tmp/root
mkdir -p "$fs"/{dev,proc,sys,run,tmp,root,var,usr/bin,etc/X11}
chmod 1777 "$fs/tmp"
cd "$base"
cp -a --parents bin sbin usr/bin/* usr/sbin/{ntfsresize,resize2fs,dumpe2fs} etc/{group,passwd,protocols,services} lib/{ld-musl-*,libc.*,firmware/rtl_nic} \
    usr/libexec/Xorg usr/share/{alsa,udhcpc,X11,libinput,OVMF/OVMF.fd} \
    usr/share/qemu/{vgabios-stdvga.bin,kvmvapic.bin,linuxboot_dma.bin} "$fs/"
# GL is disabled. Only the firmware framebuffer is needed.
rsync -a --exclude='__pycache__' --exclude='libLLVM*' --exclude='libgallium*' --exclude='dri/' --exclude='libglx.so' --exclude='systemd/' usr/lib/ "$fs/usr/lib/"
cp -L --parents lib/firmware/iwlwifi-{8265-36,QuZ-a0-jf-b0-77,QuZ-a0-hr-b0-77}.ucode.zst "$fs/"
k=$(basename lib/modules/*)
mods=(nvme ahci sd_mod usb_storage uas vfat nls_cp437 nls_utf8 efivarfs af_packet ccm cmac ctr kvm_intel kvm_amd evdev atkbd psmouse usbhid hid_generic hid_logitech_hidpp hid_multitouch hid_apple xhci_pci ehci_pci uhci_hcd
      virtio_pci virtio_net e1000 e1000e igb igc r8169 realtek cdc_ether r8152 iwlwifi iwlmvm
      snd_hda_intel snd_hda_codec_generic snd_usb_audio)
for f in lib/modules/"$k"/kernel/sound/hda/codecs/realtek/*.ko.*; do
    mods+=("$(basename "${f%%.ko.*}")")
done
source "$here/modules.sh"
source "$here/../partition/stage.sh"
install -m755 "$here/wifi" "$fs/bin/debug-wifi"
cp "$here/xorg.conf" "$fs/etc/X11/"
gcc -shared -nostdlib -fPIC -Os -Wall -Werror -o "$fs/install/plan.so" "$here/../partition/plan.c" "$here/../partition/display.c"
# Read-only Debug guest. Reuse the release Live entry and x64 loader.
guest="$fs/guest.img"
mkfs.fat -C --invariant -F16 "$guest" 16384 >/dev/null
mmd -i "$guest" ::EFI ::EFI/BOOT ::boot
mcopy -i "$guest" "$system/EFI/BOOT/BOOTX64.EFI" ::EFI/BOOT/
mcopy -i "$guest" "$system"/boot/{native-x86-64.elf,native.cat} ::boot/
if [[ -f "$system/boot/Alpine.bgrx" ]]; then mcopy -i "$guest" "$system/boot/Alpine.bgrx" ::boot/; fi
if [[ -f "$system/boot/quz.ucode" ]]; then mcopy -i "$guest" "$system/boot/quz.ucode" ::boot/; fi
sed 's/^timeout:.*/timeout: 0/; /protocol: multiboot2/a\    cmdline: hosted
' "$iso/boot/limine/limine.conf" > "$tmp/limine.conf"
mcopy -i "$guest" "$tmp/limine.conf" ::/
cp boot/vmlinuz-lts "$iso/boot/host.kernel"
cd "$fs"
find . -print0 | sort -z | cpio -o -0 -H newc --owner=0:0 --quiet | zstd -q -T4 -5 -o "$iso/boot/host.img"
