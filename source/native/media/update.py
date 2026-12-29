#!/usr/bin/env python3
"""Prepare, sign and verify a portable NativeOS system update."""

import argparse
from hashlib import sha256
from pathlib import Path
from struct import Struct, unpack_from
import sys

from cryptography.exceptions import InvalidSignature

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "packages"))
from catalog import ROOT, owner_key, read_root, replace, require

# Same signed length as the v2 Store header, with a separate purpose tag.
HEADER = Struct("<8sII32s224x")
MAGIC = b"NUPD01\r\n"
CAP = 8 * 1024 * 1024


def message(image, generation):
    require(1 <= generation <= 0xffffffff, "invalid release generation")
    require(512 <= len(image) <= CAP and image.startswith(b"MZ"), "invalid image")
    pe = unpack_from("<I", image, 60)[0]
    require(pe + 94 <= len(image) and image[pe:pe+6] == b"PE\0\0\x64\x86"
            and unpack_from("<H", image, pe + 24)[0] == 0x20b
            and unpack_from("<H", image, pe + 92)[0] == 10
            and b"NATIVE01" in image and b"NSYS01\r\n" in image,
            "expected a portable x86-64 NativeOS EFI application with recovery support")
    return HEADER.pack(MAGIC, generation, len(image), sha256(image).digest())


def verify(image, manifest, public):
    require(len(manifest) == HEADER.size + 64, "invalid update manifest size")
    generation = HEADER.unpack_from(manifest)[1]
    data = message(image, generation)
    require(data == manifest[:HEADER.size], "image or signed fields changed")
    public.verify(manifest[HEADER.size:], data)
    return generation


def main():
    p = argparse.ArgumentParser(description=__doc__)
    actions = p.add_subparsers(dest="action", required=True)
    for action in ("prepare", "sign", "attach", "verify"):
        q = actions.add_parser(action)
        q.add_argument("efi", type=Path)
        if action in ("prepare", "sign"):
            q.add_argument("--generation", required=True, type=int)
        if action == "sign":
            q.add_argument("--vault", type=Path, required=True)
        if action == "attach":
            q.add_argument("message", type=Path)
            q.add_argument("signature", type=Path)
        q.add_argument("path", type=Path)
    a = p.parse_args()
    with a.efi.open("rb") as f:
        image = f.read(CAP + 1)
    if a.action == "prepare":
        data = message(image, a.generation)
        require(a.path.resolve() != a.efi.resolve(), "choose a separate output path")
        replace(a.path, data)
        print("Ready for detached Ed25519 signing", sha256(data).hexdigest())
        return
    if a.action == "sign":
        data = message(image, a.generation)
        manifest = data + owner_key(a.vault).sign(data)
    elif a.action == "attach":
        require(a.message.stat().st_size == HEADER.size and a.signature.stat().st_size == 64,
                "expected 272-byte message and 64-byte signature")
        manifest = a.message.read_bytes() + a.signature.read_bytes()
    else:
        require(a.path.stat().st_size == HEADER.size + 64, "invalid manifest size")
        manifest = a.path.read_bytes()
    generation = verify(image, manifest, read_root(ROOT))
    if a.action != "verify":
        inputs = {x.resolve() for x in vars(a).values() if isinstance(x, Path) and x is not a.path}
        require(a.path.resolve() not in inputs, "choose a separate output path")
        replace(a.path, manifest)
    print(f"Verified NativeOS system generation {generation}, SHA-256 {sha256(image).hexdigest()}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, InvalidSignature) as exc:
        raise SystemExit(f"Update rejected. {str(exc) or 'Signature verification failed.'}") from None
