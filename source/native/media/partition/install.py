"""Local console for the NativeOS media host. No network or VM required."""
import ctypes as c
import fcntl
import os
from contextlib import contextmanager
from hashlib import sha256
from pathlib import Path
import struct
import sys
import tempfile
import termios
import tty
import textwrap
import uuid
import zlib

import resize as r
from resize import MIB, Refused, require, tool

MULTIBOOT = sys.argv[1:] == ["--multiboot"]
BIOS = MULTIBOOT and "native_fw=BIOS" in Path("/proc/cmdline").read_text().split()
ROOT = Path("/mnt")
EFI = ROOT / "EFI"
OS = EFI / "NativeOS"
BOOT = EFI / "BOOT/BOOTX64.EFI"
WORK = ROOT / "workspace"
ESP = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
PAYLOAD = Path("/run/payload/EFI/NativeOS")
RADIO = "iwlwifi-QuZ-a0-jf-b0-77.ucode"
lib = c.CDLL("/install/plan.so")
for fn in (lib.scan, lib.select_gap, lib.boot_gap, lib.edit, lib.commit_plan):
    fn.restype = c.c_char_p
row = (c.c_uint64 * 3)()


class Refresh(Exception):
    pass


class Cancel(Exception):
    pass


lines = []
title = b"Install and maintenance"


def draw(prompt=None):
    if graphics:
        visible = lines[-18:] + [b">  " + prompt.encode()] if prompt is not None else lines[-19:]
        lib.view_draw(title, (c.c_char_p * len(visible))(*visible), len(visible))


def say(text):
    print("   " + text.replace("\n", "\n   "))
    if graphics:
        for line in text.split("\n"):
            lines.extend(s.encode("ascii", "replace") for s in textwrap.wrap(line, 76) or [""])
        del lines[:-19]
        draw()
    if serial:
        print(text, file=serial, flush=True)


def heading(name):
    global title
    title = name.encode()
    lines.clear()
    print("\033[2J\033[H\n   \033[1;37mNativeOS   \033[1;36m/   "+name+"\033[0m")
    print("   \033[36m"+"-"*70+"\033[0m\n")


def key(prompt=None):
    draw(prompt)
    ch = sys.stdin.read(1).lower()
    if ch in ("", "\x1b", "\x03"):
        raise Cancel
    return ch


def number(prompt, maximum=None, default=None):
    say(prompt + (f" [{default}]" if default is not None else ""))
    print("   > ", end="")
    digits = ""
    while True:
        ch = key(digits)
        if maximum and ch == "r":
            raise Refresh
        if ch in "\r\n":
            print()
            return int(digits or default or 0)
        if ch in "\b\x7f" and digits:
            digits = digits[:-1]
            print("\b \b", end="")
        if ch in "0123456789" and len(digits) < 10:
            digits += ch
            print(ch, end="")
            if maximum and int(digits)*10 > maximum:
                print()
                return int(digits)


def choose(items, prompt):
    require(items, "No eligible target.")
    say("\n".join(f"  {i}   {title}" for i, (title, _) in enumerate(items, 1)))
    n = number(prompt + " by number   [r] Refresh   [esc] Cancel", len(items))
    require(1 <= n <= len(items), "Invalid choice.")
    return items[n-1][1]


def confirm(word):
    print("\033[1;33m", end="")
    say(f"\nType {word} to confirm. Any other key cancels.")
    print("\033[0m   > ", end="")
    for i, ch in enumerate(word.lower()):
        if key(word[:i]) != ch:
            raise Cancel
        print(ch, end="")
    print()
    draw(word)
    return True


def checked(err):
    if err:
        raise Refused(err.decode())


def layout(info, parts):
    sector = info["sector"]
    if not parts:
        return {}
    table, raw, _ = r.gpt(info["path"], info["size"], next(iter(parts)), sector, inspect=True)
    require(table == {i: v[:2] for i, v in parts.items()}, "Kernel and GPT differ.")
    return {i: raw[(i-1)*128:i*128] for i in table}


def drive_label(info):
    label = f"{info['path']}   {info['size']//MIB} MiB   {info['transport'].upper()}"
    serial = (info["serial"] or "").strip()
    return label + (f"   Serial {serial!r}" if serial else "")


def controller(info, ns):
    route = Path("/sys/class/block", Path(info["path"]).name).resolve()
    pci = next((p for p in route.parents if p.name.startswith("0000:") and (p/"class").exists()), None)
    require(pci and int((pci/"class").read_text(), 16) == (0x010802 if ns else 0x010601),
            "Requires direct AHCI or NVMe.")
    bus, slot, fn = (int(v, 16) for v in pci.name[5:].replace(".", ":").split(":"))
    key = 0x80000000 | bus << 16 | slot << 11 | fn << 8
    device = int((pci/"device").read_text(), 16) << 16 | int((pci/"vendor").read_text(), 16)
    port = 0
    if not ns:
        ata = next((s for s in route.parts if s.startswith("ata") and s[3:].isdigit()), None)
        require(ata, "Missing SATA port.")
        # libata exposes port_no as one-based. AHCI Px registers start at zero.
        port = int(Path("/sys/class/ata_port", ata, "port_no").read_text()) - 1
        require(0 <= port < 32, "Unsupported SATA port.")
    return struct.pack("<III", key, device, port)


def disks():
    for dev in sorted(Path("/sys/block").iterdir()):
        path = "/dev/" + dev.name
        try:
            info, parts = r.hardware(path)
            if MULTIBOOT and (parts or info["transport"] == "usb" or (BIOS and info["sector"] != 512)):
                continue
            rows = layout(info, parts)
            if any(v[16:32] == source for v in rows.values()):
                continue
            # Skip hybrid ISO and multiboot USB media, including virtual CD sources.
            if b"CD001" in r.read(path, 32768, 8) or any(
                    v[56:].decode("utf-16le", "ignore").rstrip("\0").upper() == "VTOYEFI"
                    for v in rows.values()):
                continue
            ns = int((dev / "nsid").read_text()) if info["transport"] == "nvme" else 0
            if MULTIBOOT:
                controller(info, ns)
            label = drive_label(info)
            if info["transport"] == "usb":
                label += "   RAM workspace"
            yield label, (info, parts, rows, ns)
        except (Refused, OSError, ValueError, KeyError):
            continue


def recheck(target):
    info, parts, rows, _ = target
    current = r.hardware(info["path"])
    require(current == (info, parts) and layout(*current) == rows, "Disk changed. Rescan.")


def scan(f, info):
    checked(lib.scan(f.fileno(), c.c_uint64(info["size"]), info["sector"]))


def refresh(f):
    fcntl.ioctl(f.fileno(), 0x125f)  # BLKRRPART


def spaces(target, f):
    info, parts, rows, _ = target
    scan(f, info)
    unit = MIB // info["sector"]
    choices = []
    while lib.gap(len(choices), row):
        start, count, shrink = row
        title = f"Shorten FAT32 partition {shrink}" if shrink else f"Free from sector {start}"
        choices.append((f"{title}   {count//unit} MiB", (len(choices), shrink, count//unit)))
    if len(parts) < 128 and info["transport"] != "usb":
        for i, (start, count, node) in parts.items():
            try:
                kind, _ = r.filesystem(node)
            except Refused:
                continue
            if rows[i][:16] == uuid.UUID(r.TYPES[kind]).bytes_le and not any(rows[i][48:56]):
                choices.append((f"Shrink {kind}   {node}   {count//unit} MiB",
                                (None, i, count//unit-64)))
    return choose(choices, "Choose space")


def partition(target, f):
    info, parts, rows, _ = target
    scan(f, info)
    unit = MIB // info["sector"]
    i = choose([(f"{node}   {n//unit} MiB   {uuid.UUID(bytes_le=rows[i][16:32])}", i)
                for i, (_, n, node) in parts.items()], "Select a partition")
    say("\n[s] Resize FAT32    [d] Delete partition and lose access to files")
    action = key()
    require(action in "sd", "Unknown action.")
    size = number("Size in MiB") if action == "s" else 0
    require(size or action == "d", "Cannot resize to zero.")
    checked(lib.edit(i, c.c_uint64(size * unit)))
    say(f"\n{parts[i][2]}   {parts[i][1]//unit} -> {size} MiB")
    confirm("RESIZE" if size else "DELETE")
    recheck(target)
    checked(lib.commit_plan(0))
    refresh(f)
    say("Partition changes verified")


def install(target, temp):
    info, parts, rows, ns = target
    path, sector = info["path"], info["sector"]
    unit = MIB // sector
    with r.locked_disk(path) as f:
        recheck(target)
        index, shrink, maximum = spaces(target, f)
        minimum = 64 if sector == 512 else 66560//unit
        size = number(f"\nSize in MiB   {minimum} to {maximum}", default=min(maximum, 1024))
        require(minimum <= size <= maximum and size * unit <= 0xffffffff, "Outside usable range.")
        recheck(target)
        if index is None:
            plan = r.plan(path, shrink, size)
            recheck(target)
    backup = None
    if index is None:
        heading("Review   /   Shrink filesystem")
        say(f"\n{plan['node']}   {plan['fs']}   {plan['partuuid']}\n"
            f"Start sector {plan['start']} stays fixed. End sector {plan['start']+plan['count']-1} -> {plan['start']+plan['new_count']-1}\n"
            f"Shrink {plan['count']//unit} to {plan['new_count']//unit} MiB. Release {size} MiB.\n"
            "Back up first. Recovery data stays in RAM until installation succeeds.\n"
            "Shrinking is permanent even if you cancel the following installation.")
        after = r.apply(plan, temp / "resize", confirm, say)
        backup = temp / "resize.backup"
        target = next((t for _, t in disks() if t[0] == info), None)
        require(target and r.snapshot(path, shrink)[0] == after, "Resized disk changed.")
        first = plan["start"] + plan["new_count"]
        parts, rows = target[1:3]
    guid = uuid.uuid4()
    with r.locked_disk(path, writing=True) as f:
        recheck(target)
        scan(f, info)
        if index is not None:
            require(lib.gap(index, row) and row[2] == shrink and row[1]//unit == maximum, "Space changed.")
        else:
            index = 0
            while lib.gap(index, row) and (row[0] != first or row[2]):
                index += 1
            require(lib.gap(index, row) and row[1] >= size*unit, "Released gap not found.")
        checked(lib.select_gap(index, c.c_uint64(size*unit), guid.bytes_le+uuid.uuid4().bytes_le, row))
        if MULTIBOOT:
            checked(lib.boot_gap(uuid.uuid4().bytes_le if BIOS else None))
        first, count, part = row
        heading("Review   /   Install NativeOS")
        if BIOS:
            say("Create a BIOS boot partition in the alignment gap and install Limine in the MBR.")
        if backup:
            say("Shrink verified. The new partition fits inside the space you released.")
            if plan["fs"] == "ntfs":
                say("Let Windows finish the scheduled disk check next time it starts.")
        say(f"\n{path}   New NativeOS partition {part}   {size} MiB\n"
            f"{guid}   LBA {first} to {first+count-1}")
        if shrink and not backup:
            say(f"Shorten FAT32 partition {shrink} to end at LBA {first-1}.")
        confirm("RESIZE" if shrink and not backup else "INSTALL")
        recheck(target)
        say("Saving and verifying. Keep power connected.")
        checked(lib.commit_plan(0))
        try:
            refresh(f)
            new, current = r.hardware(path)
            entries = layout(new, current)
            require(new == info and current[part][:2] == (first, count)
                    and entries[part][:32] == uuid.UUID(ESP).bytes_le+guid.bytes_le,
                    "New partition identity differs.")
            node = current[part][2]
            spc = 1
            while spc < 32768//sector and count//spc >= 196608:
                spc *= 2
            # Use one-sector tracks so DOS geometry cannot shorten the FAT.
            tool("mkfs.fat", "-F", "32", "-g", "1/1", "-s", spc,
                 "-h", first if first <= 0xffffffff else 0, "-n", "NATIVEOS", node)
            fresh = new, current, entries, ns
            publish(fresh, part, backup)
        except Exception:
            if r.hardware(path)[0] == info:
                checked(lib.commit_plan(1))
                refresh(f)
            raise
        if BIOS:
            # Only a newly created, dedicated disk reaches this point.
            recheck(fresh)
            tool("limine", "bios-install", path, 2)
            os.sync()
    complete(fresh, part)


@contextmanager
def volume(target, i, write=False):
    recheck(target)
    node = target[1][i][2]
    tool("mount", "-t", "vfat", "-o", "nodev,nosuid,noexec,shortname=winnt," + ("rw" if write else "ro"), node, ROOT)
    try:
        yield
    finally:
        tool("umount", ROOT)


def profile(target, i):
    info, parts, rows, ns = target
    start, count, node = parts[i]
    sector = info["sector"]
    entry = rows[i]
    require(entry[:16] == uuid.UUID(ESP).bytes_le and not any(entry[48:56]), "Expected dedicated ESP.")
    b = r.read(node, 0, sector)
    require(0 < count <= 0xffffffff and count >= (131072 if sector == 512 else 66560)
            and b[71:82] == b"NATIVEOS   " and b[82:90] == b"FAT32   " and b[16] == 2
            and int.from_bytes(b[11:13], "little") == sector
            and int.from_bytes(b[32:36], "little") == count, "Invalid NATIVEOS FAT32.")
    data = struct.pack("<8s16sQQBBH4sI", b"NATIVE01", entry[16:32], start, count, i,
                       info["transport"] == "usb", sector if sector != 512 else 0, b[67:71], ns)
    return data + struct.pack("<I", zlib.crc32(data))


def save(path, data):
    with path.open("xb") as out:
        out.write(data)
        out.flush()
        os.fsync(out.fileno())


def publish(target, i, backup=None):
    node = target[1][i][2]
    record = profile(target, i)
    if MULTIBOOT:
        system = Path("/system")
        files = {ROOT/p.relative_to(system): p.read_bytes() for p in system.rglob("*") if p.is_file()}
        data = record + controller(target[0], target[3])
        files[ROOT/"boot/volume.bin"] = data + struct.pack("<I", zlib.crc32(data))
        files[WORK/"native.cat"] = files[ROOT/"boot/native.cat"]
    else:
        files = {OS/"Volume.bin": record, OS/"Base.bin": base,
                 WORK/"native.cat": (PAYLOAD/"Native.cat").read_bytes()}
        files[BOOT] = app
        for name in ("Alpine.bgrx", RADIO):
            if (PAYLOAD/name).is_file():
                files[OS/name] = (PAYLOAD/name).read_bytes()
    if backup:
        for entry in backup.iterdir():
            files[WORK/"resize"/entry.name] = entry.read_bytes()
    tool("fsck.fat", "-n", node)
    with volume(target, i, True):
        require(not any(ROOT.iterdir()), "Expected empty NATIVEOS partition.")
        for path, data in files.items():
            path.parent.mkdir(parents=True, exist_ok=True)
            save(path, data)
    with volume(target, i):
        if MULTIBOOT:
            require((ROOT/"boot/volume.bin").read_bytes() == files[ROOT/"boot/volume.bin"],
                    "Volume binding readback failed.")
        else:
            require(all(path.read_bytes() == data for path, data in files.items()), "Copy verification failed.")
    tool("fsck.fat", "-n", node)


def register(target, i):
    start, count, _ = target[1][i]
    guid = target[2][i][16:32]
    heading("UEFI boot menu")
    say(f"{target[1][i][2]}   {uuid.UUID(bytes_le=guid)}\n\nAppend NativeOS last in UEFI boot order.")
    confirm("BOOT")
    recheck(target)
    path = ("\\EFI\\BOOT\\" + ("BOOTIA32.EFI" if MULTIBOOT else BOOT.name) + "\0").encode("utf-16le")
    hd = struct.pack("<BBHIQQ16sBB", 4, 1, 42, i, start, count, guid, 2, 2)
    path = hd + struct.pack("<BBH", 4, 4, len(path)+4) + path + b"\x7f\xff\x04\0"
    option = struct.pack("<IIH", 7, 1, len(path)) + "NativeOS\0".encode("utf-16le") + path

    def var(name):
        return Path("/sys/firmware/efi/efivars") / (name+"-8be4df61-93ca-11d2-aa0d-00e098032b8c")

    order = var("BootOrder")
    before = order.read_bytes() if order.exists() else struct.pack("<I", 7)
    require(before[:4] == struct.pack("<I", 7) and 4 <= len(before) <= 1026 and not len(before)%2,
            "Unexpected BootOrder.")
    used = {n for n, in struct.iter_unpack("<H", before[4:])}
    if var("BootNext").exists():
        used.add(struct.unpack("<IH", var("BootNext").read_bytes())[1])
    for n in range(1024):
        slot = var(f"Boot{n:04X}")
        if slot.exists() and slot.read_bytes() == option:
            break
    else:
        slot = None
        for n in range(1024):
            if n not in used and not var(f"Boot{n:04X}").exists():
                slot = var(f"Boot{n:04X}")
                with slot.open("xb", buffering=0) as out:
                    out.write(option)
                break
        require(slot, "No available UEFI boot number.")
    require(slot.read_bytes() == option, "Boot entry readback failed.")
    if n not in {v for v, in struct.iter_unpack("<H", before[4:])}:
        require((order.read_bytes() if order.exists() else struct.pack("<I", 7)) == before,
                "Boot order changed.")
        before += struct.pack("<H", n)
        order.write_bytes(before)
    require(order.read_bytes() == before, "Boot order unverified.")
    heading("UEFI boot menu")
    say(f"UEFI entry verified   /   NativeOS   /   {target[1][i][2]}")


def complete(target, i):
    heading("Installation complete")
    if BIOS:
        say(f"BIOS installation complete   /   {target[1][i][2]}")
        return
    say(f"Install verified   /   {target[1][i][2]}\n\n[b] Add NativeOS last in UEFI boot order    [esc] Skip")
    if sys.stdin.read(1).lower() == "b":
        register(target, i)


def digest(data, generation):
    return struct.pack("<II32s", generation, len(data), sha256(data).digest())


def signed(image, sig):
    if len(sig) != 336 or sig[:8] != b"NUPD01\r\n" or not 512 <= len(image) <= 8*MIB:
        return 0
    gen = int.from_bytes(sig[8:12], "little")
    if not gen or sig[8:272] != digest(image, gen)+bytes(224) or image[:2] != b"MZ":
        return 0
    with tempfile.TemporaryDirectory() as tmp:
        msg, signature = Path(tmp)/"msg", Path(tmp)/"sig"
        msg.write_bytes(sig[:272])
        signature.write_bytes(sig[272:])
        try:
            tool("openssl", "pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
                 "-inkey", "/install/root.der", "-in", msg, "-sigfile", signature)
        except Refused:
            return 0
    return gen


def state(record):
    for directory, required, allowed in (
            (ROOT, {"EFI", "workspace"}, set()), (EFI, {"BOOT", "NativeOS"}, set()),
            (BOOT.parent, {"BOOTX64.EFI"}, set()),
            (OS, {"Volume.bin", "Base.bin"}, {"Console.key", "Alpine.bgrx", RADIO,
                                               "BankA.efi", "BankA.sig", "BankB.efi", "BankB.sig"})):
        names = {p.name for p in directory.iterdir()}
        require(required <= names <= required | allowed, "Foreign files in system directories.")
    require(WORK.is_dir() and (OS/"Volume.bin").read_bytes() == record, "Wrong disk profile.")
    original = (OS/"Base.bin").read_bytes()
    gen = int.from_bytes(original[8:12], "little")
    require(512 <= BOOT.stat().st_size <= 8*MIB and original == b"NSYS01\r\n"+digest(BOOT.read_bytes(), gen),
            "Original system changed.")
    banks = []
    for bank in "AB":
        img, sig = OS/f"Bank{bank}.efi", OS/f"Bank{bank}.sig"
        version = 0
        if img.exists() and sig.exists() and img.stat().st_size <= 8*MIB and sig.stat().st_size == 336:
            version = signed(img.read_bytes(), sig.read_bytes())
        banks.append(version if version > gen else 0)
    return gen, *banks


def existing(action):
    choices = []
    for label, target in disks():
        for i, (_, _, node) in target[1].items():
            try:
                record = profile(target, i)
                with volume(target, i):
                    if action == "I":
                        require(not any(ROOT.iterdir()), "Nonempty.")
                        old = None
                    else:
                        old = state(record)
                        if action == "A" and generation <= max(old):
                            continue
                        if action == "R" and not max(old[1:]):
                            continue
                choices.append((f"{label}   {node}", (target, i, record, old)))
            except (Refused, OSError):
                continue
    require(choices, "No eligible target." if action == "I" else "No eligible installed volume.")
    target, i, record, old = choose(choices, "Select an empty partition" if action == "I" else "Select an installation")
    if action == "E":
        return register(target, i)
    heading("Review   /   " + {"I": "Install NativeOS", "A": "Update NativeOS", "R": "Roll back"}[action])
    say(drive_label(target[0]))
    say(f"{target[1][i][2]}   {uuid.UUID(bytes_le=record[8:24])}")
    if action == "I":
        confirm("INSTALL")
        with r.locked_disk(target[0]["path"]):
            publish(target, i)
        return complete(target, i)
    update = action == "A"
    active = int(old[2] > old[1] or not any(old[1:]))
    bank = "AB"[1-active if update else active]
    word = "UPDATE" if update else "ROLLBACK"
    say(f"Generation {max(old)} -> {generation if update else max(old[0], old[2-active])}")
    confirm(word)
    with r.locked_disk(target[0]["path"]):
        with volume(target, i, True):
            require(state(record) == old, "Installation changed.")
            sig = OS/f"Bank{bank}.sig"
            sig.unlink(missing_ok=update)
            os.sync()
            if update:
                img = OS/f"Bank{bank}.efi"
                img.unlink(missing_ok=True)
                save(img, app)
                require(img.read_bytes() == app, "Update copy failed.")
                save(sig, release)
        with volume(target, i):
            expected = list(old)
            expected[1+"AB".index(bank)] = generation if update else 0
            require(state(record) == tuple(expected), "Bank readback failed.")
    say(word.capitalize()+" verified")


def run(action):
    if action in "IAER":
        return existing(action)
    target = choose(list(disks()), "Attached drives")
    info = target[0]
    heading("Partitions" if action == "P" else "Install   /   Choose space")
    identity = f"   WWN {info['wwn']!r}" if info["wwn"] else ""
    parts = (f"{node}   {count*info['sector']//MIB} MiB   LBA {start} to {start+count-1}"
             for start, count, node in target[1].values())
    say(f"{drive_label(info)}\n{info['sector']} bytes per sector{identity}\n\n" + "\n".join(parts))
    if action == "P":
        with r.locked_disk(target[0]["path"], writing=True) as f:
            recheck(target)
            partition(target, f)
    else:
        install(target, Path(tempfile.mkdtemp(dir="/run")))


def main():
    global source, app, base, release, generation
    if MULTIBOOT:
        require(BIOS or "native_fw=UEFI" in Path("/proc/cmdline").read_text().split(), "Unknown firmware.")
        require(graphics or Path("/sys/class/graphics/fb0").exists(), "No visible installer display.")
        if "lm" not in Path("/proc/cpuinfo").read_text().split():
            tables = Path("/sys/firmware/acpi/tables")
            require((tables/"APIC").exists() and not any((tables/t).exists() for t in ("DMAR", "IVRS")),
                    "i686 disk access requires a local APIC and direct DMA. Use Live on this machine.")
        source = bytes(16)
        action = "D"
        heading("Install NativeOS   /   " + ("BIOS" if BIOS else "IA32 UEFI"))
        say("Requires a fully blank SATA AHCI or NVMe drive. Back up your files first.")
    else:
        req = Path(sys.argv[1]).read_bytes()[4:]
        require(len(req) in (49, 385), "Invalid media selection.")
        action = chr(req[0])
        source, release = req[1:17], req[49:]
        heading("Install and maintenance")
        say("Back up your files before making changes.\n")
        if action in "DIA":
            Path("/run/payload").mkdir()
            tool("mount", "-t", "vfat", "-o", "loop,ro,nodev,nosuid,noexec,shortname=winnt",
                 "/guest.img", "/run/payload")
            app = (PAYLOAD.parent/"BOOT/BOOTX64.EFI").read_bytes()
            require(sha256(app).digest() == req[17:49], "EFI differs from the checked boot image.")
            generation = signed(app, release)
            require(generation or (not release and action != "A"), "No valid signed system release.")
            base = b"NSYS01\r\n" + digest(app, generation)
    while True:
        try:
            run(action)
            if action != "E":
                return
            say("[enter] Check another boot entry   [esc] Finish")
            if sys.stdin.read(1) not in "\r\n":
                return
        except Refresh:
            heading("Rescan drives")
        except Cancel:
            say("\nCancelled. Completed operations remain in effect.")
            return


if __name__ == "__main__":
    serial = open("/dev/ttyS0", "w") if "ttyS0" in Path("/proc/consoles").read_text() else None
    original = termios.tcgetattr(0)
    try:
        tty.setcbreak(0)
        graphics = lib.view_open()
        if serial and graphics:
            print("NativeOS installer framebuffer", file=serial, flush=True)
        current = termios.tcgetattr(0)
        current[3] &= ~termios.ISIG  # Ctrl+C cancels prompts only, never an active write.
        termios.tcsetattr(0, termios.TCSANOW, current)
        try:
            main()
        except (Refused, OSError, ValueError, KeyError, IndexError) as e:
            say(f"\nStopped. {e}\nInspect the disk if writes began.")
        say("\nRemove the installation media. Press r to restart.")
        for ch in iter(lambda: sys.stdin.read(1), ""):
            if ch.lower() == "r":
                break
    finally:
        lib.view_close()
        termios.tcsetattr(0, termios.TCSANOW, original)
