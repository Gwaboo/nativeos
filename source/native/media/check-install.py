#!/usr/bin/env python3
"""Exercise the production installer with disposable Q35 disks and OVMF variables."""
import filecmp
import pathlib
import shutil
import struct
import tempfile
import time
import uuid
import zlib

from check import Guest, MiB, run

ESP = uuid.UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b").bytes_le
GLOBAL = uuid.UUID("8be4df61-93ca-11d2-aa0d-00e098032b8c").bytes_le
CANARY = b"unrelated data\n" * 60000
FILES = {"hello.txt": b"Preserve my files.\n", "filled.dat": bytes(range(256))*12289}


def variable(raw, key):
    """Read one live EFI global from either OVMF variable-header layout."""
    name = (key+"\0").encode("utf-16le")
    start = 0
    while True:
        at = raw.find(GLOBAL+name, start)
        if at < 0:
            raise AssertionError("missing OVMF variable "+key)
        start = at+1
        n, size = struct.unpack_from("<II", raw, at-8)
        if n == len(name) and any(raw[at-i:at-i+3] == b"\xaa\x55\x3f" for i in (16, 44)):
            data = at+16+n
            assert size <= len(raw)-data
            return raw[data:data+size]


def registration(vars_path, before, guid, part, first):
    raw = vars_path.read_bytes()
    order = variable(raw, "BootOrder")
    assert order[:-2] == before and order[-2:] not in [before[i:i+2] for i in range(0, len(before), 2)]
    option = variable(raw, "Boot%04X" % int.from_bytes(order[-2:], "little"))
    flags, length = struct.unpack_from("<IH", option)
    name = "NativeOS\0".encode("utf-16le")
    assert flags == 1 and option[6:6+len(name)] == name
    path = option[6+len(name):]
    assert len(path) == length
    assert path[:42] == struct.pack("<BBHIQQ16sBB", 4, 1, 42, part, first, 64*2048, guid, 2, 2)
    file = "\\EFI\\BOOT\\BOOTX64.EFI\0".encode("utf-16le")
    assert path[42:] == struct.pack("<BBH", 4, 4, 4+len(file)) + file + b"\x7f\xff\x04\x00"


def create(root, mode):
    disk = root/"test.img"
    with disk.open("xb") as dst:
        dst.truncate((162 if mode == "resize" else 96)*MiB)
        if mode == "hidden":
            dst.seek(10*MiB)
            dst.write(b"still in use")
    if mode in ("sata", "hidden"):
        return disk
    size = 160 if mode == "resize" else 8
    run("sgdisk", "-o", "-n", f"1:2048:+{size}M", "-t", "1:0700", str(disk))
    with disk.open("r+b") as dst:
        dst.seek(MiB)
        if mode != "resize":
            dst.write(CANARY)
            dst.seek(9*MiB-len(CANARY))
            dst.write(CANARY)
        else:
            donor = root/"donor.img"
            with donor.open("xb") as f:
                f.truncate(size*MiB)
            run("mkfs.fat", "-F32", "-n", "SHARED", "-h", "2048", str(donor))
            for name, data in FILES.items():
                (root/name).write_bytes(data)
                run("mcopy", "-i", str(donor), str(root/name), "::"+name)
            with donor.open("rb") as src:
                shutil.copyfileobj(src, dst)
    return disk


def part_info(disk, number):
    with disk.open("rb") as f:
        f.seek(1024+(number-1)*128)
        entry = f.read(128)
    kind, guid, first, last = struct.unpack_from("<16s16sQQ", entry)
    return kind, guid, first, last-first+1


def check_fat(root, disk, first, count):
    out = root/"readback.img"
    with disk.open("rb") as src, out.open("wb") as dst:
        src.seek(first*512)
        for _ in range(count//2048):
            dst.write(src.read(MiB))
    assert out.stat().st_size == count*512
    run("fsck.fat", "-n", str(out))
    return str(out)


def choose(guest, refresh=False):
    guest.expect("Live starts in")
    guest.key("i","d")
    guest.expect("Fixed drives")
    guest.key("1")
    guest.expect("Choose space")
    if refresh:
        guest.key("r")
        expect_again(guest, "Fixed drives", 2)
        guest.key("1")
        expect_again(guest, "Choose space", 2)
    guest.key("1")
    guest.expect("Size in MiB")
    guest.key("6", "4", "ret")


def expect_again(guest, text, count):
    end = time.monotonic()+15
    while time.monotonic() < end:
        if guest.serial.read_text(errors="replace").count(text) >= count:
            return
        time.sleep(.1)
    raise AssertionError("missing repeated prompt "+text)


def exercise(root, mode):
    disk = create(root, mode)
    sata = mode == "sata"
    readonly = mode in ("hidden", "cancel")
    if readonly:
        shutil.copyfile(disk, root/"before.img")
    previous = part_info(disk, 1)
    vars_path = root/(mode+".fd")
    with Guest(root, disk, mode, sata=sata) as guest:
        choose(guest, mode == "cancel")
        if mode == "hidden":
            guest.expect("Disk is unreadable or contains data", timeout=45)
        else:
            word = "resize" if mode == "resize" else "install"
            guest.expect("Type "+word.upper(), timeout=45)
            guest.screen(mode+"-review")
            if mode == "cancel":
                guest.key("esc")
                expect_again(guest, "Fixed drives", 3)
            else:
                guest.key(*word)
                guest.expect("Install verified", timeout=60)
                guest.key("b")
                guest.expect("Type BOOT")
                before = variable(vars_path.read_bytes(), "BootOrder")
                guest.key(*"boot")
                guest.expect("UEFI entry verified")
                guest.screen(mode+"-complete")
        guest.quit()
    if readonly:
        assert filecmp.cmp(root/"before.img", disk, shallow=False)
        print("PASS", mode, "unchanged disk", flush=True)
        return
    part = 1 if sata else 2
    kind, guid, first, count = part_info(disk, part)
    assert kind == ESP and any(guid) and count == 64*2048
    assert first == {"sata": 1, "nvme": 9, "resize": 97}[mode]*2048
    registration(vars_path, before, guid, part, first)
    vol = f"{disk}@@{first*512}"
    binding = run("mtype", "-i", vol, "::EFI/NativeOS/Volume.bin")
    with disk.open("rb") as f:
        f.seek(first*512+67)
        serial = f.read(4)
    expected = struct.pack("<8s16sQQI4sI", b"NATIVE01", guid, first, count, part, serial, 0 if sata else 1)
    assert binding == expected+struct.pack("<I", zlib.crc32(expected))
    shutil.copyfile(vars_path, root/"installed.fd")
    with Guest(root, disk, "installed", sata=sata, reuse_vars=True) as guest:
        guest.expect("NativeOS starts in")
        guest.desktop()
        guest.shutdown()
    assert b"DESKTOP" in run("mdir", "-i", vol, "::workspace").upper()
    check_fat(root, disk, first, count)
    assert b"No problems found" in run("sgdisk", "-v", str(disk))
    if mode == "resize":
        assert part_info(disk, 1) == (*previous[:3], 96*2048)
        donor = check_fat(root, disk, 2048, 96*2048)
        for name, data in FILES.items():
            assert run("mtype", "-i", donor, "::"+name) == data
    if mode == "nvme":
        assert part_info(disk, 1) == previous
        with disk.open("rb") as f:
            for offset in (MiB, 9*MiB-len(CANARY)):
                f.seek(offset)
                assert f.read(len(CANARY)) == CANARY
    print("PASS", mode, "install, UEFI boot order, installed writes, shutdown, GPT and FAT", flush=True)


if __name__ == "__main__":
    for scenario in ("cancel", "hidden", "nvme", "sata", "resize"):
        with tempfile.TemporaryDirectory() as temp:
            exercise(pathlib.Path(temp), scenario)
