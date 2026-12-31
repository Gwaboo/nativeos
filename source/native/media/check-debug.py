#!/usr/bin/env python3
"""Exercise the real ISO's Debug entry through a second, isolated VM."""
import argparse
from pathlib import Path
import tempfile
import time

from guest import Guest, MiB, digest


def check(root, iso, screens):
    disk=root/"canary.img"
    with disk.open("xb") as f:
        f.write(b"NativeOS Debug must leave this disk unchanged")
        f.truncate(96*MiB)
    before=digest(disk)
    with Guest(root,disk,"debug",iso,debug=True,screens=screens) as g:
        g.expect("Live starts in",45)
        g.screen("menu")
        g.key("i")
        g.expect("Install and maintenance")
        g.screen("install")
        g.key("esc","d")
        g.expect("NativeOS Debug guest",90)
        # The Debug host must pass the active framebuffer size to QEMU.
        with (g.screens/"menu.png").open("rb") as png:
            png.seek(16)
            width=int.from_bytes(png.read(4),"big")
            height=int.from_bytes(png.read(4),"big")
        g.expect(f"xres={width},yres={height},",5)
        g.expect("lease of ",60)
        g.expect("handing off",200)
        assert g.serial.read_text(errors="replace").count("Live starts in")==1
        # Nested software emulation can take several seconds per redraw.
        time.sleep(25)
        g.screen("debug-desktop")
        g.key("meta_l")
        time.sleep(5)
        g.screen("debug-start")
        for key in ("end","ret","right","ret"):
            g.key(key)
            time.sleep(1)
        g.expect("NativeOS Debug stopped",60)
        assert g.q.wait(timeout=15)==0
    assert digest(disk)==before
    print("PASS Debug, host DHCP, guest handoff, keyboard shutdown and unchanged disk")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso",type=Path)
    parser.add_argument("--screens",type=Path)
    args=parser.parse_args()
    if args.screens:
        args.screens.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp),args.iso.resolve(strict=True),args.screens)
