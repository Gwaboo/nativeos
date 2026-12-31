# Make room for NativeOS from Ubuntu Live

Skip this step when the NativeOS installer already lists suitable unallocated
space. This optional offline helper releases space at the end of **one**
plain ext4 or NTFS partition. It leaves the gap unallocated for the separate
NativeOS installer. It never formats a volume, moves a partition start,
edits EFI files or selects a target automatically.

**Back up your files to a different disk and check that you can restore
them.** Power loss or storage errors during a resize can destroy data.
The GPT backup only protects partition metadata. Use reliable power.
For Windows, finish any pending disk checks, disable hibernation and Fast
Startup, then fully shut down. If encryption is enabled, use your operating
system's own supported partition tools instead.

## Prepare and review

1. Start **Try Ubuntu** from separate live media. Open the `partition`
   folder on the NativeOS ISO or `source/native/media/partition` in the
   repository. Open a terminal there. Use Python 3, `util-linux`, `fdisk`,
   `gdisk`, `udev`, `e2fsprogs` and `ntfs-3g`. Install missing packages
   in the live session if necessary.
2. Close disk editors. Unmount **every** partition on the target and ensure
   none is active swap. Keep it unmounted. Mount another writable drive for
   your plan, GPT backup and receipt. A live desktop's temporary storage
   disappears on reboot.
3. Run `python3 resize.py list`. Match the whole disk by capacity and serial
   number and match the partition by its full device path and PARTUUID.
   Run the command again whenever you need to refresh.
4. Save a preview. The example releases 1,024 MiB from partition 3 of an
   internal SATA disk. Replace the disk, partition number, amount and path
   with your choices. For an NVMe partition named `/dev/nvme1n1p3`, the
   whole disk argument is `/dev/nvme1n1` and the partition argument is `3`.

   ```sh
   sudo python3 resize.py plan /dev/sda 3 1024 /media/ubuntu/BACKUP/room.json
   ```

   The last number gives the **space to release in MiB**. Check the
   filesystem ID, serial, start, old end and proposed end.
   The preview only writes the plan file on your backup drive.
5. In the same live session, request a fresh preflight.

   ```sh
   sudo python3 resize.py apply /media/ubuntu/BACKUP/room.json
   ```

   Press Enter to cancel. Only type the exact displayed phrase if the
   target and amount are correct. The helper repeats the checks under a
   whole-disk lock after confirmation. Changes to disk identity, boot
   session, GPT, volume identity or sampled header invalidate the preview.
   Save a new plan under a new name to make changes.
6. Wait for verification. If it fails, stop and inspect the disk.
   After success, restart directly into the NativeOS ISO. Press **i**
   then **d**, check the drive and the newly available space, and confirm
   installation in that gap. You can skip the intermediate Windows boot.
   Let the scheduled NTFS check finish the next time Windows starts.

## Scope and recovery

Supported targets are fixed SATA or NVMe disks with 512, 1024, 2048 or 4096-byte logical sectors,
a conventional 128-entry GPT and a MiB-aligned, ordinary Linux filesystem
or Microsoft Basic Data partition. The filesystem must already fill that
partition. Keep at least 64 MiB in the original partition. Release at least
64, 65, 130 or 260 MiB respectively for the logical sector sizes above. Allow additional free space for your files and the installation.
The helper rejects damaged or conflicting GPTs, special attributes on the
target, active mounts, swap or stacked devices, and unsupported filesystems.
It cannot detect every concurrent raw writer. Keep other disk tools closed.

Before resizing, the helper saves and reads back `room.json.backup/gpt.bin`
and records the original layout in `before.json`. It checks and shrinks
the filesystem **first**, verifies its new size, then uses `sfdisk -N`
to shorten only the selected GPT entry. It cross-checks both GPT copies,
all entries, Linux's partition view and the filesystem before writing
`verified.json`. NTFS checks here cover the boot sectors and basic
consistency. Windows performs the full check.

If any operation stops after writes begin, **do not install into the gap,
repeat the shrink or blindly restore the old GPT**. Keep the disk offline,
preserve the backup folder and error, and inspect both the filesystem and
partition geometry before recovery. A filesystem may already be smaller
than its partition. The operation is not atomic across power failure.

## References and testing

The sequence follows the [GParted manual](https://gparted.org/display-doc.php?name=help-manual),
[resize2fs](https://manpages.ubuntu.com/manpages/noble/man8/resize2fs.8.html),
[ntfsresize](https://manpages.ubuntu.com/manpages/noble/man8/ntfsresize.8.html),
[sfdisk](https://manpages.ubuntu.com/manpages/noble/man8/sfdisk.8.html)
and [systemd block device locking](https://systemd.io/BLOCK_DEVICE_LOCKING/).

In the source checkout, `python3 -B check.py` uses temporary sparse files
and the real filesystem and GPT tools. Device discovery, kernel partition
nodes and udev are simulated. No loop device or physical disk is required.
