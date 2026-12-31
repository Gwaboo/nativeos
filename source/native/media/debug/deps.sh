#!/bin/bash
# Populate a private Alpine build root. No host packages or mounts are changed.
set -euo pipefail
dest=${1:?Supply an empty directory on a Linux filesystem}
mkdir -p "$dest"
[[ -z $(ls -A "$dest") ]] || { echo "Expected an empty directory" >&2; exit 1; }
cd "$dest"
curl -fLSs https://dl-cdn.alpinelinux.org/alpine/v3.23/releases/x86_64/alpine-minirootfs-3.23.8-x86_64.tar.gz -o base.tgz
echo '56e2810205c17a5dff78cdd7b2c2af4ccdef16f18d765d5bb0f527438b136676  base.tgz' | sha256sum -c
tar xf base.tgz
cp /etc/resolv.conf etc/
chroot . /sbin/apk add --no-scripts --no-progress python3 ntfs-3g-progs e2fsprogs-extra lsblk blkid sfdisk sgdisk dosfstools openssl \
    linux-lts systemd-efistub kmod eudev \
    qemu-system-x86_64 qemu-ui-sdl qemu-audio-alsa ovmf xorg-server xf86-video-fbdev \
    xf86-input-libinput xkbcomp xkeyboard-config linux-firmware-rtl_nic linux-firmware-intel wpa_supplicant
chroot . /sbin/apk list --installed > packages.txt
