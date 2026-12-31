# Assemble one hybrid ISO from the two desktops, x64 setup and Linux hosts.
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
iso="$tmp/iso"
extra=$(($(stat -c %s "$loader/BOOTIA32.EFI")+$(stat -c %s "$loader/BOOTX64.EFI")))
img="$tmp/esp.img"
mkdir "$iso"
source media/efi-volume.sh
volume "$img" NATIVE21 "$((payload+extra+$(stat -c %s "$tmp/Host.efi")))" ::EFI/NativeOS/Setup.efi
mcopy -i "$img" "$tmp/Host.efi" ::EFI/NativeOS/
if [[ -n ${NATIVE_UPDATE_MANIFEST:-} ]]; then
    python3 -B media/update.py verify "$out/native.efi" "$NATIVE_UPDATE_MANIFEST"
    mcopy -i "$img" "$NATIVE_UPDATE_MANIFEST" ::EFI/NativeOS/Update.sig
fi
if [[ -n ${NATIVE_QUZ_FIRMWARE:-} ]]; then
    mcopy -i "$img" "$NATIVE_QUZ_FIRMWARE" ::EFI/NativeOS/iwlwifi-QuZ-a0-jf-b0-77.ucode
fi
cp boot/multiboot/README.md "$iso/README.TXT"
cp media/README.md "$iso/UEFI-GUIDE.TXT"
cp media/updates.md "$iso/updates.md"
mkdir "$iso/partition"
cp media/partition/README.md "$iso/partition/"
mkdir "$iso/licenses"
cp "$NATIVE_DEBUG_ROOT/packages.txt" "$iso/licenses/alpine-packages.txt"
cp media/debug/{build.sh,modules.sh,deps.sh,init,wifi,xorg.conf} "$iso/licenses/"
cp drivers/wifi/quz/LICENCE.iwlwifi_firmware "$iso/licenses/"
cp network/https/BearSSL-LICENSE.txt "$iso/licenses/BearSSL.txt"
cp dev/tiny/vendor/COPYING "$iso/licenses/TinyCC.txt"
# Ship the compiler sources and guest linker scripts with the image.
tar --sort=name --mtime=@0 --owner=0 --group=0 -czf "$iso/TinyCC-source.tar.gz" \
    dev/examples/{window,edu,pch,sata,pci}.c dev/tiny/vendor \
    dev/tiny/{include/native.h,include/driver.h,config.h,guest.c,guest.ld,nxlink.h,runtime.h,build.sh,pack.py,unpack.h,README.md}
mkdir -p "$iso/boot/limine" "$iso/EFI/BOOT"
cp "$loader"/limine-{bios.sys,bios-cd.bin} "$iso/boot/limine/"
cp "$loader"/{LICENSE,3RDPARTY.md} "$iso/boot/limine/"
cp "$loader"/BOOT{IA32,X64}.EFI "$iso/EFI/BOOT/"
cp "$out"/native-{ia-32,x86-64}.elf packages/seed/native.cat "$iso/boot/"
conf="$iso/boot/limine/limine.conf"
cp boot/multiboot/limine.conf "$conf"
if [[ -f "$wall" ]]; then
    cp "$wall" "$iso/boot/Alpine.bgrx"
    printf '    module_path: boot():/boot/Alpine.bgrx\n    module_string: wall\n' >> "$conf"
fi
bash media/partition/build32.sh "$iso" "$loader"
cat >>"$conf" <<'EOF'
/Install NativeOS
    if_loader_arch: ia-32
    protocol: linux
    path: boot():/boot/install.kernel
    module_path: boot():/boot/install.img
    cmdline: quiet console=tty0 console=ttyS0,115200 fbcon=nodefer native_fw=${FW_TYPE}
EOF
mlabel -i "$img" ::NATIVEHOST
mcopy -i "$img" "$loader"/BOOT{IA32,X64}.EFI ::EFI/BOOT/
host_entry(){
    cat >>"$conf" <<EOF
/$1
    if_loader_arch: x86-64
    protocol: efi
    path: fslabel(NATIVEHOST):/EFI/NativeOS/Setup.efi
    cmdline: NativeOS-$2
EOF
}
host_entry Debug D
host_entry "Install and maintenance" I
mv "$img" "$iso/esp.img"
xorriso -as mkisofs -quiet -R -J -V NATIVEOS -o "$tmp/NativeOS.iso" \
  -b boot/limine/limine-bios-cd.bin -no-emul-boot -boot-load-size 4 -boot-info-table \
  --efi-boot esp.img -efi-boot-part --efi-boot-image --protective-msdos-label "$iso"
"$loader/limine" bios-install "$tmp/NativeOS.iso"
