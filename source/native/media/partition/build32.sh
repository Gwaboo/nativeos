#!/bin/bash
# The small Linux host is only loaded when Install is selected on BIOS or IA32.
set -euo pipefail
iso=$(realpath "$1")
loader=$(realpath "$2")
base=$(realpath "${NATIVE_INSTALL32_ROOT:-$HOME/.cache/nativeos/installer-x86}")
here=$(realpath media/partition)
enter=(chroot "$base")
if ((EUID)); then enter=(sudo "${enter[@]}"); fi
tmp=$(mktemp -d "$base/tmp/native-install.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
fs=$tmp/root
mkdir -p "$fs"/{dev,proc,sys,run,tmp,root,var,sbin,usr/bin,etc,install,mnt,system/boot/limine,system/EFI/BOOT}
mkdir -p "$tmp/src/native"/{boot,filesystem,media/partition}
cp -r boot/disk "$tmp/src/native/boot/"
cp filesystem/*.h "$tmp/src/native/filesystem/"
cp -r ../display "$tmp/src/"
cp "$here"/{plan,display}.c "$tmp/src/native/media/partition/"
cp "$loader"/{limine.c,limine-bios-hdd.h} "$tmp/"
"${enter[@]}" /bin/sh -ec '
    cd "$1"
    gcc -D_FILE_OFFSET_BITS=64 -Os -o root/sbin/limine limine.c
    gcc -D_FILE_OFFSET_BITS=64 -Os -shared -fPIC -Wall -Werror -o root/install/plan.so src/native/media/partition/*.c
' sh "${tmp#"$base"}"
cp "$here"/{install,resize}.py "$fs/install/"
install -m755 "$here/../debug/init" "$fs/init"
cp "$iso"/boot/{native-*.elf,native.cat} "$fs/system/boot/"
if [[ -f "$iso/boot/Alpine.bgrx" ]]; then cp "$iso/boot/Alpine.bgrx" "$fs/system/boot/"; fi
cp "$loader/limine-bios.sys" "$fs/system/boot/limine/"
cp "$loader/BOOTIA32.EFI" "$fs/system/EFI/BOOT/"
sed 's/^timeout:.*/timeout: 0/;s|^/NativeOS Live|/NativeOS|' "$iso/boot/limine/limine.conf" > "$fs/system/boot/limine/limine.conf"
printf '    module_path: boot():/boot/volume.bin\n    module_string: disk\n' >> "$fs/system/boot/limine/limine.conf"
cd "$base"
cp -a --parents bin sbin usr/bin/python3* etc/{group,passwd} lib/*.so* usr/lib/lib{blkid,bz2,crypto,econf,expat,fdisk,ffi,gcc_s,gdbm*,json-c,kmod,lzma,mount,mpdec,ncursesw,python3*,readline,smartcols,ssl,uuid,z,zstd}.so* usr/lib/udev "$fs/"
rsync -a --exclude='__pycache__' usr/lib/python3.*/ "$fs/usr/lib/$(basename usr/lib/python3.*)/"
k=$(basename lib/modules/*)
mods=(simpledrm nvme ahci sd_mod vfat nls_cp437 nls_utf8 efivarfs evdev atkbd psmouse usbhid hid_generic xhci_pci ehci_pci uhci_hcd)
source "$here/../debug/modules.sh"
cp boot/vmlinuz-lts "$iso/boot/install.kernel"
cp "$here/build32.sh" "$iso/licenses/"
"${enter[@]}" /sbin/apk info -v > "$iso/licenses/alpine-x86-packages.txt"
cd "$fs"
find . -print0 | sort -z | cpio --quiet -o -0 -H newc --owner 0:0 | zstd -q -T0 -3 > "$iso/boot/install.img"
