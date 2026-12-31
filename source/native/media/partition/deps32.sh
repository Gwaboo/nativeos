#!/bin/bash
# Prepare the x86 installer root once, separate from the x64 Debug host.
set -euo pipefail
dest=${1:?Supply an empty directory on a Linux filesystem}
mkdir -p "$dest"
cd "$dest"
[[ -z $(ls -A) ]] || { echo "Expected an empty directory" >&2; exit 1; }
curl -fLSs https://dl-cdn.alpinelinux.org/alpine/v3.23/releases/x86/alpine-minirootfs-3.23.8-x86.tar.gz -o base.tgz
tar xf base.tgz
cp /etc/resolv.conf etc/
chroot . /sbin/apk add --no-scripts --no-progress python3 ntfs-3g-progs e2fsprogs-extra openssl dosfstools lsblk blkid sfdisk sgdisk kmod eudev linux-lts gcc musl-dev linux-headers
