# Sourced by pack.sh. The nested Linux guest still boots the original EFI.
iso="$tmp/iso"
mv "$iso/README.TXT" "$iso/UEFI-GUIDE.TXT"
cp boot/multiboot/README.md "$iso/README.TXT"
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
mren -i "$img" ::EFI/BOOT/BOOTX64.EFI ::EFI/NativeOS/Setup.efi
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
cp "$tmp/NativeOS.iso" "$out/NativeOS.iso"
