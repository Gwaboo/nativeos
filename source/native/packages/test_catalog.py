"""Local fixtures only. No signing secret is saved or fetched."""
import sys
from pathlib import Path
from unittest.mock import patch
from urllib.error import URLError
import catalog as c

out = Path(sys.argv[1])
key = c.Ed25519PrivateKey.generate()
pub = key.public_key()
c.export_root(out / "test_root.h", pub)
counter = Path("dev/examples/counter.c").read_bytes().replace(b"\r\n", b"\n")
v1, v2 = [(out / f"elapsed{i}.o").read_bytes() for i in (1, 2)]


def package(name, seq, version, elf, source=counter):
    blob = c.build(key, seq, 1000, 2000, [(version, elf), (1, source)])
    (out / name).write_bytes(blob)
    return blob


a = package("v1.cat", 1, 1, v1)
b = package("v2.cat", 2, 2, v2)
package("reissued.cat", 3, 2, v2)
package("downgrade.cat", 4, 1, v1)
package("foreign.cat", 4, 2, b"not a trusted executable")
package("invalid-c.cat", 4, 2, v2, b"int main() { syscall(1); }")
bad = bytearray(b[:192])
bad[32 + 40] = 1  # undeclared dependency
(out / "dependency.cat").write_bytes(bad + key.sign(bytes(bad)) + b[256:])
(out / "forged.cat").write_bytes(b[:192] + bytes(64) + b[256:])
(out / "corrupt.cat").write_bytes(b[:-1] + bytes([b[-1] ^ 1]))
(out / "short.cat").write_bytes(b[:-20])
(out / "trailing.cat").write_bytes(b + b"X")


def reject(fn, *args):
    try:
        fn(*args)
    except (ValueError, c.InvalidSignature, OSError):
        return
    raise AssertionError("bad input accepted")


one = c.verify(a, pub, 1000)
two = c.verify(b, pub, 1999)
c.forward(one, two)
reject(c.forward, two, one)
reject(c.verify, b, pub, 2000)
reject(c.verify, b, pub, 999)
reject(c.verify, a, pub, 1000, 2)
reject(c.verify, b, c.Ed25519PrivateKey.generate().public_key(), 1200)
reject(c.verify, b + b"X", pub, 1200)
for url in ("http://github.com/a", "https://github.com.evil.test", "https://github.com:8080",
            "https://token@github.com/", "file:///tmp/signed.cat"):
    reject(c.check_url, url)
reject(c.fetch, "../../not-a-release")
with patch.object(c.urllib.request, "build_opener") as create:
    client = create.return_value
    response = client.open.return_value.__enter__.return_value
    response.status = 200
    response.geturl.return_value = "https://release-assets.githubusercontent.com/test"
    response.headers = {"Content-Length": str(len(b))}
    response.read.return_value = b
    assert c.fetch("v21.0") == b
    client.open.assert_called_once_with(c.REPO + "v21.0/native.cat", timeout=15)
    response.read.assert_called_once_with(c.LIMIT + 1)
    response.read.return_value = b[:-1]
    reject(c.fetch, "v21.0")
    response.headers = {"Content-Length": str(c.LIMIT + 1)}
    reject(c.fetch, "v21.0")
    client.open.side_effect = URLError("offline")
    reject(c.fetch, "v21.0")
print("PASS signed metadata, tag and redirect policy, interrupted and oversized GitHub downloads")


def cli(*args):
    with patch.object(sys, "argv", ["catalog.py", "--root", str(out / "owner.h"), *map(str, args)]):
        c.main()


# Exercise the documented owner workflow. Keep the signing PEM in memory.
public = out / "owner-public.pem"
public.write_bytes(pub.public_bytes(c.ser.Encoding.PEM, c.ser.PublicFormat.SubjectPublicKeyInfo))
cli("pin", public)
reject(cli, "pin", public)
owner = out / "owner.cat"
private = key.private_bytes(c.ser.Encoding.PEM, c.ser.PrivateFormat.PKCS8, c.ser.NoEncryption())


def sign(generation, version, source="dev/examples/counter.c"):
    with patch.object(Path, "read_bytes", return_value=private):
        cli("pack", "--key", "memory.pem", "--generation", generation,
            "--counter", source, "--counter-version", version, owner)


sign(2, 1)
cli("verify", owner, "--minimum", 2)
reject(cli, "verify", owner, "--minimum", 3)
first = owner.read_bytes()
changed = out / "changed.c"
changed.write_bytes(b"int main(void) { return 42; }\n")
reject(sign, 3, 1, changed)
assert owner.read_bytes() == first
sign(3, 2, changed)
second = owner.read_bytes()
with patch.object(c, "fetch", return_value=first):
    reject(cli, "fetch", "v2", owner)
    assert owner.read_bytes() == second
    cli("fetch", "v2", out / "fresh.cat", "--minimum", 2)
    assert (out / "fresh.cat").read_bytes() == first
print("PASS owner key pin, signed release, immutable versions, minimum generation and saved rollback floor")
seed = Path("packages/seed/native.cat").read_bytes()
assert seed == Path("../../docs/catalog/native.cat").read_bytes(), "published and offline catalogues differ"
generation, entries = c.verify(seed, c.read_root(c.ROOT), c.HEADER.unpack_from(seed)[3])
assert generation >= 2 and entries[0][0] == 2
pin = Path("packages/seed/elapsed_pin.h").read_text("ascii")
release = bytes(int(x, 16) for x in c.re.findall(r"0x([0-9a-f]{1,2})", pin))
assert seed[256:] == release + counter, "unexpected executable or source in catalogue"
(out / "release.cat").write_bytes(seed)
print("PASS published and offline catalogues match the approved Elapsed object and Counter source")
