#!/usr/bin/env python3
"""Release a contiguous tail for NativeOS from an offline Ubuntu Live session."""

import argparse
from contextlib import contextmanager
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import struct
import subprocess
import sys
import uuid
import zlib

SECTORS = (512, 1024, 2048, 4096)
MIB = 1024 * 1024
TYPES = {"ext4": "0fc63daf-8483-4772-8e79-3d69d8477de4",
         "ntfs": "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"}
COLUMNS = "NAME,PATH,TYPE,MAJ:MIN,SIZE,RO,RM,LOG-SEC,TRAN,SERIAL,WWN,MOUNTPOINTS"


class Refused(Exception):
    pass


def require(ok, why):
    if not ok:
        raise Refused(why)


def tool(*args, stdin=""):
    cmd = list(map(str, args))
    r = subprocess.run(cmd, input=stdin, capture_output=True, encoding="utf-8",
                       errors="replace", env={**os.environ, "LC_ALL": "C"})
    if r.returncode:
        raise Refused(f"{cmd[0]} exited {r.returncode}. {(r.stdout + r.stderr)[-800:]!r}")
    return r.stdout


def read(path, start, count):
    with open(path, "rb", buffering=0) as f:
        f.seek(start)
        b = f.read(count)
    require(len(b) == count, f"Short read on {path}")
    return b


def flush(path):
    with open(path, "rb", buffering=0) as f:
        os.fsync(f.fileno())


def save(path, body):
    # Never overwrite an older plan, receipt or recovery file.
    with path.open("x", encoding="ascii") as f:
        json.dump(body, f, indent=2)
        f.write("\n")
        f.flush()
        os.fsync(f.fileno())
    fd = os.open(path.parent, os.O_DIRECTORY | os.O_RDONLY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def backup_location(file):
    kind = tool("findmnt", "--target", file.parent, "--noheadings", "--output", "FSTYPE").strip()
    require(kind and kind not in {"overlay", "tmpfs", "ramfs", "squashfs", "iso9660", "aufs"},
            "Select a writable, persistent backup drive outside the live session.")


def disk_path(disk):
    require(isinstance(disk, str) and re.fullmatch(r"/dev/(sd[a-z]+|nvme[0-9]+n[0-9]+)", disk),
            "Choose a whole internal SATA or NVMe disk by its current /dev name.")
    require(stat.S_ISBLK(os.lstat(disk).st_mode), "Expected a block device.")
    return disk


@contextmanager
def locked_disk(disk, writing=False):
    # Closing the writable descriptor releases the lock and notifies udev.
    disk_path(disk)
    with open(disk, "r+b" if writing else "rb", buffering=0) as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield


def hardware(disk, number):
    """Reject any use of the entire disk, including other mounted partitions."""
    disk_path(disk)
    tree = json.loads(tool("lsblk", "-JbT", "-o", COLUMNS, disk))["blockdevices"]
    require(len(tree) == 1, "Cannot uniquely identify this disk.")
    dev = tree[0]
    sector = int(dev["log-sec"])
    require(dev["type"] == "disk" and dev["path"] == disk and not dev["rm"]
            and dev["tran"] in ("ata", "sata", "nvme") and sector in SECTORS,
            "Requires a fixed SATA or NVMe disk with a supported logical sector size.")
    swaps = {os.path.realpath(x.split()[0]) for x in Path("/proc/swaps").read_text().splitlines()[1:]}
    parts = {}
    for node in [dev, *dev.get("children", [])]:
        path = node["path"]
        sysdev = Path("/sys/dev/block") / node["maj:min"]
        devno = os.lstat(path)
        require(stat.S_ISBLK(devno.st_mode) and
                node["maj:min"] == f"{os.major(devno.st_rdev)}:{os.minor(devno.st_rdev)}",
                "Block device changed during discovery.")
        require(not node["ro"] and not any(node["mountpoints"]) and path not in swaps
                and not any((sysdev / "holders").iterdir()),
                f"{path} is mounted, in use, read-only or active swap. Stop.")
        if node is dev:
            sequence = (sysdev / "diskseq").read_text().strip()
            continue
        require(node["type"] == "part" and not node.get("children"),
                "This disk contains a stacked block device.")
        index = int((sysdev / "partition").read_text())
        require(index not in parts, "Duplicate kernel partition numbers.")
        # Linux sysfs reports start in units of 512 bytes even on 4Kn media.
        start = int((sysdev / "start").read_text()) * 512
        require(start % sector == 0 and node["size"] % sector == 0, "Unaligned kernel partition.")
        parts[index] = (start // sector, node["size"] // sector, path)
    require(number in parts, "Partition number is missing.")
    identity = {k: dev[k] for k in ("path", "size", "serial", "wwn", "maj:min")}
    identity.update(sector=sector, diskseq=sequence, boot=Path("/proc/sys/kernel/random/boot_id").read_text().strip())
    return identity, parts


def gpt(disk, nbytes, number, sector):
    """Read and cross-check both standard GPTs independently of the editor."""
    require(sector in SECTORS, "Unsupported logical sector size.")
    tail = 1 + 16384 // sector
    sectors = nbytes // sector
    require(nbytes % sector == 0 and sectors > 2 * tail + 1 and 1 <= number <= 128, "Invalid disk geometry.")
    pmbr = read(disk, 0, sector)
    require(pmbr[510:512] == b"\x55\xaa" and pmbr[446] == 0 and pmbr[450] == 0xee
            and struct.unpack_from("<II", pmbr, 454) == (1, min(0xffffffff, sectors - 1))
            and not any(pmbr[462:510]), "Missing or hybrid protective MBR.")
    copies = []
    for h, other, pos in [(1, sectors - 1, 2), (sectors - 1, 1, sectors - tail)]:
        header = read(disk, h * sector, sector)
        sig, ver, size, crc, reserved, here, there, lo, hi, guid, entries, count, width, check = \
            struct.unpack_from("<8sIIIIQQQQ16sQIII", header)
        require((sig, ver, size, reserved, here, there, entries, count, width)
                == (b"EFI PART", 65536, 92, 0, h, other, pos, 128, 128)
                and tail + 1 <= lo <= hi < sectors - tail and any(guid)
                and zlib.crc32(header[:16] + bytes(4) + header[20:92]) == crc,
                "Unsupported or damaged GPT header.")
        raw = read(disk, pos * sector, 16384)
        require(zlib.crc32(raw) == check, "Damaged GPT partition array.")
        copies.append((lo, hi, guid, raw))
    require(copies[0] == copies[1], "The two GPT copies disagree.")
    parts, ids = {}, set()
    for i in range(128):
        row = raw[i * 128:(i + 1) * 128]
        if not any(row[:16]):
            require(not any(row), "Non-empty unused GPT entry.")
            continue
        start, end, flags = struct.unpack_from("<QQQ", row, 32)
        require(lo <= start <= end <= hi and any(row[16:32]) and row[16:32] not in ids,
                "Invalid or duplicated partition identity.")
        require(all(end < a or start >= a + n for a, n in parts.values()), "Overlapping partitions.")
        ids.add(row[16:32])
        parts[i + 1] = (start, end - start + 1)
    require(number in parts, "Missing GPT partition.")
    i = (number - 1) * 128
    require(not any(raw[i + 48:i + 56]), "Partition has protected or special GPT attributes.")
    # util-linux may standardise the obsolete end CHS of the protective entry.
    fingerprint = pmbr[:451] + pmbr[454:] + guid + struct.pack("<QQ", lo, hi)
    return parts, raw, fingerprint


def snapshot(disk, number):
    identity, kernel = hardware(disk, number)
    table, raw, stamp = gpt(disk, identity["size"], number, identity["sector"])
    require({n: (a, b) for n, (a, b, _) in kernel.items()} == table,
            "Kernel and GPT disagree. Refresh the disk list.")
    node = kernel[number][2]
    start, count = table[number]
    i = (number - 1) * 128
    identity.update(partition=number, node=node, start=start, count=count,
                    type=str(uuid.UUID(bytes_le=raw[i:i + 16])),
                    partuuid=str(uuid.UUID(bytes_le=raw[i + 16:i + 32])),
                    layout=hashlib.sha256(stamp + raw).hexdigest())
    return identity, stamp, raw


def filesystem(node):
    fields = dict(x.split("=", 1) for x in tool("blkid", "-p", "-o", "export", node).splitlines()
                  if "=" in x)
    require(fields.get("TYPE") in TYPES and fields.get("UUID") and "PTTYPE" not in fields,
            "Only plain ext4 or NTFS volumes are supported. No encryption, RAID or nested tables.")
    return fields["TYPE"], fields["UUID"]


def ext4_size(node):
    info = tool("dumpe2fs", "-h", node)
    fields = {a.strip(): b.strip() for a, b in
              (x.split(":", 1) for x in info.splitlines() if ":" in x)}
    require(fields["Filesystem state"] == "clean" and "Journal device" not in fields
            and "needs_recovery" not in fields["Filesystem features"].split(),
            "ext4 needs recovery or has an external journal.")
    block = int(fields["Block size"])
    return block, int(fields["Block count"]) * block


def ntfs_fit(node, size, sector):
    boot = read(node, 0, sector)
    sectors = struct.unpack_from("<Q", boot, 40)[0]
    require(boot[3:11] == b"NTFS    " and boot[510:512] == b"\x55\xaa"
            and struct.unpack_from("<H", boot, 11)[0] == sector
            and 0 < size - sectors * sector <= boot[13] * sector
            and boot == read(node, size - sector, sector),
            "NTFS size or alternate boot sector does not match the intended partition.")


def editor(disk, number, sectors, *, preview):
    opts = ["--no-act"] if preview else []
    # The caller holds the disk lock from revalidation through readback.
    tool("sfdisk", *opts, "--lock=no", "--wipe", "never", "--wipe-partitions", "never",
         "-N", number, disk, stdin=f"size={sectors}\n")


def plan(disk, number, mib):
    require(type(number) is int and 1 <= number <= 128 and type(mib) is int and mib >= 64,
            "Select a valid partition and at least 64 MiB to release.")
    data, _, _ = snapshot(disk, number)
    node = data["node"]
    kind, fsid = filesystem(node)
    require(data["type"] == TYPES[kind], "GPT type disagrees with the filesystem.")
    sector = data["sector"]
    unit = MIB // sector
    require(mib >= (64 if sector == 512 else 66560 // unit), "Gap too small for a FAT32 installation.")
    count = data["count"] - mib * unit
    require(data["start"] % unit == 0 and count % unit == 0 and count >= 64 * unit,
            "Use MiB-aligned partitions and retain at least 64 MiB.")
    goal = count * sector
    if kind == "ext4":
        block, old = ext4_size(node)
        require(old == data["count"] * sector and goal % block == 0, "ext4 geometry differs.")
        tool("e2fsck", "-fn", node)
        minimum = int(tool("resize2fs", "-P", node).strip().split()[-1])
        require(minimum > 0 and goal >= minimum * block + 16 * MIB,
                "Leave more headroom above the estimated ext4 minimum.")
    else:
        ntfs_fit(node, data["count"] * sector, sector)
        names = tool("ntfsls", "--all", "--system", node).casefold().splitlines()
        require("hiberfil.sys" not in names,
                "Windows hibernation file found. Disable hibernation and fully shut down first.")
        tool("ntfsresize", "--no-action", "--size", goal, node)
    editor(disk, number, count, preview=True)
    return dict(data, fs=kind, fsuuid=fsid, release_mib=mib, new_count=count,
                volume=hashlib.sha256(read(node, 0, MIB)).hexdigest())


def display(p):
    unit = MIB // p["sector"]
    last = p["start"] + p["count"] - 1
    print(f"Disk {p['path']}   {p['size'] // MIB} MiB   serial {p['serial']!r}   WWN {p['wwn']!r}")
    print(f"Partition {p['node']}   {p['partuuid']}   {p['fs']}   {p['fsuuid']}")
    print(f"Start {p['start']} unchanged. Last sector {last} -> {p['start'] + p['new_count'] - 1}.")
    print(f"Size {p['count'] // unit} -> {p['new_count'] // unit} MiB. "
          f"Release {p['release_mib']} MiB at the end. Other partitions stay in place.")


def shrink(p):
    node, n, sector = p["node"], p["new_count"], p["sector"]
    if p["fs"] == "ext4":
        tool("e2fsck", "-pf", node)
        tool("resize2fs", node, f"{n * sector // 512}s")
        flush(node)
        tool("e2fsck", "-fn", node)
        require(ext4_size(node)[1] == n * sector, "Unexpected resized ext4 length.")
    else:
        tool("ntfsresize", "--size", n * sector, node, stdin="y\n")
        flush(node)
        ntfs_fit(node, n * sector, sector)
    require(filesystem(node) == (p["fs"], p["fsuuid"]), "Filesystem identity changed.")


def commit(p, backup):
    disk, number, mib = p["path"], p["partition"], p["release_mib"]
    require(plan(disk, number, mib) == p, "Disk changed during confirmation. Nothing applied.")
    backup.mkdir(mode=0o700)
    table = backup / "gpt.bin"
    tool("sgdisk", "--backup=" + str(table), disk)
    flush(table)
    save(backup / "before.json", p)
    before, stamp, raw = snapshot(disk, number)
    require(all(p[k] == v for k, v in before.items())
            and hashlib.sha256(read(p["node"], 0, MIB)).hexdigest() == p["volume"],
            "Disk changed during backup.")
    sector = p["sector"]
    saved = table.read_bytes()
    # GPT tools may store only the first 512 bytes of each header block.
    width = (len(saved) - len(raw)) // 3
    require(width in (512, sector), "Unexpected GPT backup geometry.")
    expected = b"".join(read(disk, pos, width) for pos in (0, sector, p["size"]-sector)) + raw
    require(saved == expected, "The saved GPT differs from the source.")
    print(f"GPT saved to {table}. Shrinking {p['node']} first. Do not interrupt.", flush=True)
    shrink(p)
    require(snapshot(disk, number) == (before, stamp, raw),
            "Disk changed after filesystem resize. Keeping the original partition end.")
    print("Filesystem verified. Committing the partition end.", flush=True)
    editor(disk, number, p["new_count"], preview=False)
    flush(disk)
    return stamp, raw


def apply(p, file):
    disk, number, mib = p["path"], p["partition"], p["release_mib"]
    with locked_disk(disk):
        require(plan(disk, number, mib) == p, "Plan is stale. Refresh and save a new one.")
    display(p)
    print("Back up your data first. Power loss can destroy files. Close all disk tools.")
    confirm = f"SHRINK {p['node']} {p['partuuid'][:8]} {mib}"
    if input(f"Type {confirm} to apply, or Enter to cancel\n> ") != confirm:
        print("Cancelled. No changes made.")
        return
    backup = file.with_name(file.name + ".backup")
    with locked_disk(disk, writing=True):
        stamp, raw = commit(p, backup)
    tool("udevadm", "settle", "--timeout=20")
    after, new_stamp, new_raw = snapshot(disk, number)
    expected = bytearray(raw)
    struct.pack_into("<Q", expected, (number - 1) * 128 + 40, p["start"] + p["new_count"] - 1)
    require(new_stamp == stamp and new_raw == expected and after["count"] == p["new_count"]
            and all(v == p[k] for k, v in after.items() if k not in {"count", "layout"}),
            "Partition readback failed. Stop and inspect.")
    require(filesystem(p["node"]) == (p["fs"], p["fsuuid"]), "Volume readback failed.")
    if p["fs"] == "ntfs":
        ntfs_fit(p["node"], p["new_count"] * p["sector"], p["sector"])
        tool("ntfsfix", "--no-action", p["node"])
    else:
        tool("e2fsck", "-fn", p["node"])
    save(backup / "verified.json", after)
    print(f"Verified both GPT copies, filesystem and kernel. Proof saved in {backup}.")
    if p["fs"] == "ntfs":
        print("Boot Windows and let its scheduled disk check complete before continuing.")
    print("Boot NativeOS installation media. Refresh and select the unallocated space.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("list", help="refresh disk and partition information")
    create = commands.add_parser("plan", help="preflight and save a preview")
    create.add_argument("disk")
    create.add_argument("partition", type=int)
    create.add_argument("release_mib", type=int)
    create.add_argument("file", type=Path)
    commands.add_parser("apply", help="rescan, confirm and apply a saved preview").add_argument(
        "file", type=Path)
    args = parser.parse_args()
    if args.action == "list":
        print(tool("lsblk", "-o", "PATH,SIZE,TYPE,TRAN,FSTYPE,PARTUUID,SERIAL,MOUNTPOINTS"))
        return
    require(os.geteuid() == 0 and sys.stdin.isatty(), "Use an interactive root terminal in Ubuntu Live.")
    require(re.search(r"(^|\s)boot=(casper|live)(\s|$)", Path("/proc/cmdline").read_text()),
            "Start Ubuntu Live from separate installation media.")
    os.umask(0o077)
    file = args.file.absolute()
    backup_location(file)
    if args.action == "apply":
        require(stat.S_ISREG(file.lstat().st_mode) and file.stat().st_size <= 65536, "Invalid plan file.")
        p = json.loads(file.read_text())
        disk = p["path"]
    else:
        disk = args.disk
    if args.action == "plan":
        with locked_disk(disk):
            p = plan(disk, args.partition, args.release_mib)
        display(p)
        save(file, p)
        print(f"Saved {file}. No changes to the disk.")
    else:
        require(shutil.which("udevadm") and shutil.which("sgdisk"), "Install udev and gdisk first.")
        if p.get("fs") == "ntfs":
            require(shutil.which("ntfsfix"), "Install ntfs-3g first.")
        apply(p, file)


if __name__ == "__main__":
    try:
        main()
    except (Refused, OSError, KeyError, IndexError, TypeError, ValueError, EOFError, KeyboardInterrupt) as e:
        sys.exit(f"Stopped. {e} If writes began, keep the backup and inspect both GPT and filesystem before retrying.")
