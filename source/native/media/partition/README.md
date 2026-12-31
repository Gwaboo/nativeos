# Install alongside NTFS or ext4

Boot the NativeOS ISO on BIOS or UEFI. Choose **Install and maintenance**, then press **d**.
The ISO starts its temporary Linux host in RAM and opens the local installer.
No network, second live image or intermediate reboot is needed.

**Make a verified external backup first.** Keep recovery keys available and
use reliable power. Shut down the other operating system fully. For NTFS,
disable hibernation and Fast Startup first. The installer refuses a volume
with a hibernation file, even if Windows appears shut down.

1. Check the drive path, serial, capacity and partition boundaries. Prefer
   unallocated space if you already have enough. Press **r** to rescan.
2. Select **Shrink ntfs** or **Shrink ext4** on the intended data partition.
   Enter the number of MiB to **release for NativeOS**. Leave enough space
   for files and future updates on the original system.
3. Review the filesystem, partition GUID and the proposed size. Type
   **SHRINK** only if the details match. The last letter starts the resize.
4. After verification, check the new partition and type **INSTALL**.
   Esc at this point leaves the verified shrink in place and the gap unused.
   Keep power connected until installation and readback finish.
5. On UEFI, optionally press **b** and type **BOOT** to append NativeOS to the
   firmware menu. Remove the ISO and press **r** to restart.

For NTFS, [ntfsresize](https://manpages.ubuntu.com/manpages/tenacious/man8/ntfsresize.8.html)
schedules a check for the next Windows startup. Allow it to finish then.
You can start the installed NativeOS first.

## What the installer checks

Shrinking requires a clean, unmounted, unencrypted, MiB-aligned NTFS or
ext4 partition on a fixed SATA or NVMe disk with matching standard GPTs
and a spare entry. Mounted, held, read-only and swap devices are excluded.
Use the original system's tools for encrypted volumes. Leave Windows EFI,
reserved and recovery partitions untouched.

The installer runs a filesystem preflight and checks the partition editor's
preview. It rechecks the disk identity and layout at confirmation, saves
the GPT in RAM, shrinks the filesystem first and verifies the new size.
Only then does it shorten the partition. It checks both GPT copies, the
kernel partition map and the filesystem before offering the exact gap.

After installation, /workspace/resize contains gpt.bin, before.json and
verified.json. These are metadata records, not file backups. Until the copy
succeeds they exist only in RAM. Never blindly restore the pre-shrink GPT
over an installation. If a write or verification fails, stop and inspect
the disk before retrying.
