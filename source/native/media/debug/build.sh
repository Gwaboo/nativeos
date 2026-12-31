#!/bin/bash
# Build one firmware-loadable Linux image with the installer and guest in RAM.
set -euo pipefail
base=$(realpath "${NATIVE_DEBUG_ROOT:?Run media/debug/deps.sh first}")
here=$(realpath "$(dirname "$0")")
guest=$(realpath "$1")
out=$(realpath -m "$2")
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
mods=(loop nvme ahci sd_mod usb_storage uas vfat nls_cp437 nls_utf8 efivarfs af_packet ccm cmac ctr kvm_intel kvm_amd evdev atkbd psmouse usbhid hid_generic hid_logitech_hidpp hid_multitouch hid_apple xhci_pci ehci_pci uhci_hcd
      virtio_pci virtio_net e1000 e1000e igb igc r8169 realtek cdc_ether r8152 iwlwifi iwlmvm
      snd_hda_intel snd_hda_codec_generic snd_usb_audio)
for f in lib/modules/"$k"/kernel/sound/hda/codecs/realtek/*.ko.*; do
    mods+=("$(basename "${f%%.ko.*}")")
done
for mod in "${mods[@]}"; do
    modprobe -d "$base" -S "$k" --show-depends "$mod"
done | awk '$1=="insmod"{print $2}' | sort -u >"$tmp/modules"
while read -r f; do cp --parents "${f#"$base"/}" "$fs/"; done <"$tmp/modules"
cp --parents lib/modules/"$k"/modules.{builtin,builtin.modinfo,order} "$fs/"
# Use Alpine's matching kmod. The host depmod may lack gzip support.
lib/ld-musl-x86_64.so.1 --library-path lib:usr/lib sbin/depmod -b "$fs" "$k"
test -s "$fs/lib/modules/$k/modules.dep"
modprobe -d "$fs" -S "$k" --show-depends evdev >/dev/null
install -m755 "$here/init" "$fs/init"
install -m755 "$here/wifi" "$fs/bin/debug-wifi"
cp "$here/xorg.conf" "$fs/etc/X11/"
mkdir "$fs/install" "$fs/mnt"
cp "$here"/../partition/{install,resize}.py "$fs/install/"
gcc -shared -nostdlib -fPIC -Os -Wall -Werror -o "$fs/install/plan.so" "$here/../partition/plan.c" "$here/../partition/display.c"
# RFC 8410 SubjectPublicKeyInfo, using the same public key as the boot loader.
python3 - "$here/../../packages/release.h" "$fs/install/root.der" <<'PYKEY'
from pathlib import Path
import sys,re
key=bytes(int(x,16) for x in re.findall(r'0x[0-9a-fA-F]{2}',Path(sys.argv[1]).read_text()))
assert len(key)==32
Path(sys.argv[2]).write_bytes(bytes.fromhex("302a300506032b6570032100")+key)
PYKEY
cp "$guest" "$fs/guest.img"
cd "$fs"
find . -print0 | sort -z | cpio -o -0 -H newc --owner=0:0 --quiet | zstd -q -T4 -5 -o "$tmp/initrd"
printf 'ID=nativeos-host\nNAME="NativeOS Media"\n' >"$tmp/os"
# Bind scanout before the installer switches tty1 to graphics mode.
printf '%s\0' 'quiet fbcon=nodefer console=tty0 console=ttyS0,115200 panic=10' >"$tmp/cmd"
stub="$base/usr/lib/systemd/boot/efi/linuxx64.efi.stub"
kernel="$base/boot/vmlinuz-lts"
# PE virtual addresses include the stub image base. Align each new section.
addr=$(objdump -h "$stub" | awk '$2==".reloc"{print "0x"$4}')
args=()
section(){
    addr=$(((addr+65536)&~65535))
    args+=(--add-section "$1=$2" --change-section-vma "$1=$addr" --set-section-flags "$1=contents,alloc,load,readonly,data")
    addr=$((addr+$(stat -c%s "$2")))
}
section .osrel "$tmp/os"
section .cmdline "$tmp/cmd"
section .linux "$kernel"
section .initrd "$tmp/initrd"
objcopy "${args[@]}" "$stub" "$out"
