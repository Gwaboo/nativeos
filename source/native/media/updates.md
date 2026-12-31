# Preparing a system release

The portable installer keeps the initial `EFI/BOOT/BOOTX64.EFI` as a recovery
desktop and loader. For normal use follow [Offline system updates](README.md#offline-system-updates).
These steps are for the release owner.

## Create release media

Build the portable application once. Keep the exact bytes until packaging is
complete. A build without a detached release signature can run Live and
Install if firmware accepts it. It cannot offer an OS update.

For a Secure Boot release, use a signing certificate trusted by your target
firmware. Set `NATIVE_SB_KEY` and `NATIVE_SB_CERT` to paths outside the
checkout and output directories. The first packaging pass runs `sbsign`
and leaves the signed EFI application in the build directory. Keep the
private key off the ISO. The installer never enrolls keys or changes the
firmware's Secure Boot settings.

```sh
cd source/native
out=build/portable
export NATIVE_SB_KEY=/secure/owner.key
export NATIVE_SB_CERT=/secure/owner.crt
unset NATIVE_UPDATE_MANIFEST
BUILD_DIR="$out" bash media/pack.sh
unset NATIVE_SB_KEY NATIVE_SB_CERT
```

If firmware signing is unnecessary, use this build step instead.

```sh
cd source/native
out=build/portable
BUILD_DIR="$out" bash build.sh --efi-only
```

Now prepare the Ed25519 release record from the **final EFI bytes**.
Signing the EFI file again after this step would change those bytes.

```sh
python3 -B media/update.py prepare "$out/native.efi" "$out/message.bin" --generation 21020001
```

Choose a strictly increasing unsigned 32-bit generation for every distinct
release. Zero is reserved for an unsigned development install. Keep an owner
ledger of generation, version and SHA-256. Sign the exact 272 bytes of
`message.bin` with the Ed25519 key matching `packages/release.h` on an offline
signer. Return the 64-byte detached signature as `signature.bin`.

```sh
python3 -B media/update.py attach "$out/native.efi" "$out/message.bin" "$out/signature.bin" "$out/Update.sig"
```

For the Windows DPAPI owner account, a single command can replace both
`prepare` and `attach`. Keep the vault outside the checkout and all build
and release directories. The following command expects a private path
in the `NATIVE_OWNER_VAULT` environment variable.

```powershell
python -B media/update.py sign build/portable/native.efi build/portable/Update.sig --generation 21020001 --vault $env:NATIVE_OWNER_VAULT
```

Return to the original build environment in `source/native`. Use
`--pack-only` to package the same EFI file and its detached release
signature. Publish only this final ISO.

```sh
out=build/portable
# For Secure Boot, supply the original certificate and key again.
# The existing NativeOS EFI is verified unchanged. Only Debug is signed here.
# export NATIVE_SB_KEY=/secure/owner.key NATIVE_SB_CERT=/secure/owner.crt
python3 -B media/update.py verify "$out/native.efi" "$out/Update.sig"
NATIVE_UPDATE_MANIFEST="$out/Update.sig" BUILD_DIR="$out" bash media/pack.sh --pack-only
unset NATIVE_SB_KEY NATIVE_SB_CERT
python3 -B media/check.py "$out/NativeOS.iso"
python3 -B media/check-update.py "$out/NativeOS.iso"
```

The second test makes a development install on a synthetic NVMe volume and
updates it using the signed ISO. It checks signature rejection, unrelated
EFI files, cancellation, replay, boot, corrupted payload recovery, partial
write recovery, rollback, workspace retention and a neighboring partition.
Set `NATIVE_NEXT_ISO` to a second, higher-generation signed ISO to test both
banks and rollback to an intermediate release as well. No keys are needed
on the test machine.

## What the loader checks

The release record uses the existing Ed25519 verifier with a distinct
`NUPD01\r\n` tag. This is followed by the little-endian generation and
image byte count, both 32 bits, a SHA-256 digest, 224 reserved zero bytes
and the detached 64-byte signature. The signed image is limited to 8 MiB.
The catalogue has a separate format, signature and update policy.

Installation records the recovery image digest, byte count and generation
in `EFI/NativeOS/Base.bin`. The updater rechecks the partition binding,
FAT and GPT layout, directory allowlist, recovery image and selected
generation after confirmation. It invalidates the **inactive** bank,
writes and reads back the new image, then writes the detached signature
last and verifies the result. A bank can only start with a matching
signature, digest and length. The loader tries the newest valid release
above the recovery generation, then the older bank, then the original
system. Rollback removes the newest valid bank's commitment. A later
update may reuse that storage.

The signature authenticates the selected payload inside the running
installer and the original loader. Firmware Secure Boot signing is separate.
Trust the original installation media and protect the physical disk. The
generation check prevents accidental replay relative to the current
installation. It is local state and has no hardware-backed monotonic counter.
FAT has no journal. The design preserves a working image during ordinary
interrupted writes but cannot recover from a failed device or arbitrary
filesystem damage. Changes to the loader, trusted key or partition format
require a new installation. No key is embedded in the media except the
public verification key.
