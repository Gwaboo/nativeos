#!/usr/bin/env python3
"""Exercise a signed release and recovery on a disposable NVMe image."""

import os
from pathlib import Path
import shutil
from struct import unpack_from
from tempfile import TemporaryDirectory

from check import Guest, MiB, digest, iso, run
from update import ROOT, read_root, verify


def payload(media):
    """Locate the appended ESP in this project's GPT optical/USB image."""
    with media.open("rb") as f:
        hdr = f.read(1024)
        assert hdr[512:520] == b"EFI PART"
        f.seek(unpack_from("<Q", hdr, 584)[0] * 512 + 128)
        esp = f.read(128)
        assert esp[:16] == bytes.fromhex("28732ac11ff8d211ba4b00a0c93ec93b")
        return str(media) + "@@" + str(unpack_from("<Q", esp, 32)[0] * 512)


def read(vol, path):
    return run("mtype", "-i", vol, "::" + path)


def write(root, vol, path, data):
    temp = root / "copy.bin"
    temp.write_bytes(data)
    run("mcopy", "-o", "-i", vol, str(temp), "::" + path)


def check(root):
    efipath = "EFI/BOOT/BOOTX64.EFI"
    folder = "EFI/NativeOS/"
    sigpath = folder + "Update.sig"
    app = read(payload(iso), efipath)
    sig = read(payload(iso), sigpath)
    generation = verify(app, sig, read_root(ROOT))
    disc = root / "test.iso"
    shutil.copyfile(iso, disc)
    run("mdel", "-i", payload(disc), "::" + sigpath)

    disk, fs = root / "test.img", root / "vol.img"
    with disk.open("xb") as f:
        f.truncate(128 * MiB)
    run("sgdisk", "-o", "-n", "1:2048:+96M", "-t", "1:ef00", "-n", "2:0:+16M",
        "-t", "2:0700", str(disk))
    with fs.open("xb") as f:
        f.truncate(96 * MiB)
    run("mkfs.fat", "-F32", "-n", "NATIVEOS", str(fs))
    with disk.open("r+b") as f, fs.open("rb") as src:
        f.seek(MiB)
        shutil.copyfileobj(src, f)
        f.write(b"CANARY" * 100000)
    edges = digest(disk, 0, MiB), digest(disk, 97 * MiB)
    vol = str(disk) + "@@1048576"
    with Guest(root, disk, "development", disc) as g:
        g.expect("Live starts in")
        g.key("a")
        g.expect("No valid signed system")
        g.key("ret", "i")
        g.expect("Select an empty")
        g.key("1")
        g.expect("Type INSTALL")
        g.key(*"install")
        g.expect("Install verified", timeout=45)
        g.quit()
    assert read(vol, efipath) == app
    assert read(vol, folder + "Base.bin")[8:12] == bytes(4)
    write(root, vol, "workspace/keep.txt", b"keep me")
    print("PASS unsigned build can install, cannot apply system updates as a source", flush=True)

    def refuse(media, name, text, cancel=False):
        before = digest(disk)
        with Guest(root, disk, name, media) as g:
            g.expect("Live starts in")
            g.key("a")
            g.expect(text)
            if cancel:
                g.key("1")
                g.expect("Type UPDATE")
                g.key("esc")
            g.quit()
        assert digest(disk) == before

    write(root, payload(disc), sigpath, sig[:-1] + bytes([sig[-1] ^ 1]))
    refuse(disc, "bad-signature", "No valid signed system")
    run("mmd", "-i", vol, "::EFI/Microsoft")
    refuse(iso, "foreign", "No eligible installed")
    run("mrd", "-i", vol, "::EFI/Microsoft")
    refuse(iso, "cancel", "Select an installation", cancel=True)
    print("PASS bad signature, foreign boot files and cancellation leave all disk bytes intact", flush=True)

    def action(verb, release=iso):
        with Guest(root, disk, verb, release) as g:
            g.expect("Live starts in")
            g.key("r" if verb == "rollback" else "a")
            g.expect("Select an installation")
            g.key("1")
            g.expect("Type " + verb.upper())
            g.screen(verb + "-confirm")
            g.key(*verb)
            g.expect(verb.capitalize() + " verified", timeout=45)
            g.screen(verb + "-verified")
            g.quit()
        assert read(vol, efipath) == app and read(vol, "workspace/keep.txt") == b"keep me"

    action("update")
    a = folder + "BankA."
    assert read(vol, a + "efi") == app and read(vol, a + "sig") == sig
    refuse(iso, "replay", "No eligible installed")
    print("PASS staged release read back, original boot file preserved and replay rejected", flush=True)

    def boot(version):
        with Guest(root, disk, "installed") as g:
            g.desktop()
            text = g.serial.read_text(errors="replace")
            assert "Update did not start" not in text
            assert text.count("Starting verified NativeOS generation") == int(bool(version))
            assert not version or f"Starting verified NativeOS generation {version}" in text
            g.shutdown()

    boot(generation)
    write(root, vol, a + "efi", app[:-1] + bytes([app[-1] ^ 1]))
    boot(0)
    write(root, vol, a + "efi", app)
    write(root, vol, a + "sig", sig[:100])
    boot(0)
    write(root, vol, a + "sig", sig)
    print("PASS verified chainload, damaged payload and interrupted signature recovery", flush=True)
    if os.environ.get("NATIVE_NEXT_ISO"):
        newer = Path(os.environ["NATIVE_NEXT_ISO"]).resolve(strict=True)
        next_image = read(payload(newer), efipath)
        next_sig = read(payload(newer), sigpath)
        version = verify(next_image, next_sig, read_root(ROOT))
        assert version > generation
        action("update", newer)
        b = folder + "BankB."
        assert read(vol, b + "efi") == next_image and read(vol, b + "sig") == next_sig
        assert read(vol, a + "efi") == app and read(vol, a + "sig") == sig
        boot(version)
        write(root, vol, b + "efi", next_image[:512])
        boot(generation)
        write(root, vol, b + "efi", next_image)
        action("rollback")
        boot(generation)
        print("PASS second bank, damaged new image recovery and previous release rollback", flush=True)
    action("rollback")
    boot(0)
    assert (digest(disk, 0, MiB), digest(disk, 97 * MiB)) == edges
    with disk.open("rb") as src, fs.open("wb") as out:
        src.seek(MiB)
        for _ in range(96):
            out.write(src.read(MiB))
    run("fsck.fat", "-n", str(fs))
    print("PASS confirmed rollback, original desktop, workspace, FAT and adjacent partition", flush=True)


if __name__ == "__main__":
    with TemporaryDirectory() as temp:
        check(Path(temp))
