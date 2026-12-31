#!/usr/bin/env python3
"""Exercise the actual OVMF trust boundary and a second, test-only EFI loader."""
import os
from pathlib import Path
import shutil
import tempfile
import time
from check import Guest, MiB, digest, iso, run
from guest import Guest as DebugGuest


def exercise(root):
    assert os.environ.get("NATIVE_TEST_SECURE") == "1"
    disk = root / "boot.img"
    with disk.open("xb") as f:
        f.truncate(192*MiB)
    # This partition contains only our test application at the conventional
    # Windows path. No Windows executable or production keys are necessary.
    run("sgdisk", "-o", "-n", "1:2048:+96M", "-t", "1:EF00", str(disk))
    volume = root / "fixture.fat"
    with volume.open("xb") as f:
        f.truncate(96*MiB)
    run("mkfs.fat", "-F32", "-n", "FIXTURE", str(volume))
    run("mmd", "-i", str(volume), "::EFI", "::EFI/Microsoft", "::EFI/Microsoft/Boot")
    run("mcopy", "-i", str(volume), os.environ["TEST_LOADER"], "::EFI/Microsoft/Boot/bootmgfw.efi")
    with disk.open("r+b") as dst, volume.open("rb") as src:
        dst.seek(MiB)
        shutil.copyfileobj(src, dst)
    before = digest(disk, MiB, 96*MiB)
    unsigned = Path(os.environ["TEST_UNSIGNED"])
    with Guest(root, disk, "unsigned", unsigned) as g:
        g.expect("Access Denied")
        assert "Live starts in" not in g.serial.read_text(errors="replace")
        g.quit()
    print("PASS firmware declined unsigned ISO")
    with DebugGuest(root,disk,"signed-debug",iso,debug=True) as g:
        g.expect("Secure Boot   On")
        g.key("d")
        g.expect("NativeOS Debug starting",90)
    assert digest(disk, MiB, 96*MiB)==before
    print("PASS firmware started signed Debug on disposable media",flush=True)
    with Guest(root, disk, "trusted", iso) as g:
        g.expect("Live starts in")
        g.expect("Secure Boot   On")
        time.sleep(.2)
        initial = g.screen("secure-opening")
        time.sleep(.6)
        assert initial != g.screen("secure-installer"), "boot animation failed to advance"
        g.key("down", "down", "ret", "ret")
        g.expect("Attached drives",90)
        g.key("1")
        g.expect("Choose space")
        g.expect("NativeOS installer framebuffer")
        layout = g.screen("secure-layout")
        g.key("1", "6", "4", "ret")
        g.expect("Type INSTALL")
        time.sleep(.3)
        review = g.screen("secure-review")
        assert layout != review, "installer did not paint confirmation"
        g.key(*"install")
        g.expect("Install verified", timeout=60)
        time.sleep(.25)
        assert review != g.screen("secure-saved"), "installer did not paint result"
        g.key("b")
        g.expect("Type BOOT")
        g.screen("secure-register")
        g.key(*"boot")
        g.expect("UEFI entry verified")
        time.sleep(.3)
        g.screen("secure-complete")
        g.quit()
    shutil.copyfile(root/"trusted.fd", root/"installed.fd")
    with Guest(root, disk, "installed", reuse_vars=True) as g:
        g.expect("NativeOS starts in")
        g.expect("Secure Boot   On")
        g.expect("Windows Boot Manager", timeout=1)
        time.sleep(.8)
        g.screen("secure-choice")
        g.key("down", "ret")
        g.expect("NativeOS loader fixture ran")
        g.quit()
    with Guest(root, disk, "installed", reuse_vars=True) as g:
        g.expect("Secure Boot   On")
        g.desktop()
        g.shutdown()
    assert digest(disk, MiB, 96*MiB) == before
    print("PASS signed install, boot entry, second EFI loader, NativeOS desktop and unchanged adjacent ESP")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        exercise(Path(folder))
