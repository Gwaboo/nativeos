# Shared x64 EFI volumes for Debug, Setup and disposable firmware tests.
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
    local image=$1 flag=$2 bytes=$3 dest=$4 sectors=2
    local kib=$(((bytes+65535)/65536*64+512))
    while ((kib>=sectors*32000)); do sectors=$((sectors*2)); done
    mkfs.fat -C --invariant -F16 -s "$sectors" -n NATIVELIVE "$image" "$((kib<5120?5120:kib))" >/dev/null
    mmd -i "$image" ::EFI ::EFI/BOOT ::EFI/NativeOS
    mcopy -i "$image" "$out/native.efi" "$dest"
    mcopy -i "$image" packages/seed/native.cat ::EFI/NativeOS/Native.cat
    printf %s "$flag" > "$tmp/Live.txt"
    mcopy -i "$image" "$tmp/Live.txt" ::EFI/NativeOS/
    if [[ -f "$wall" ]]; then mcopy -i "$image" "$wall" ::EFI/NativeOS/Alpine.bgrx; fi
}
volume "$tmp/guest.img" NATIVEVM "$payload" ::EFI/BOOT/BOOTX64.EFI
if [[ -n ${NATIVE_QUZ_FIRMWARE:-} ]]; then
    mcopy -i "$tmp/guest.img" "$NATIVE_QUZ_FIRMWARE" ::EFI/NativeOS/iwlwifi-QuZ-a0-jf-b0-77.ucode
fi
bash media/debug/build.sh "$tmp/guest.img" "$tmp/Host.efi"
