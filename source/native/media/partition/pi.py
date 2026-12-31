"""Reuse the Pi boot image and format the selected workspace in place."""
import fcntl
import gzip
import os
from pathlib import Path
import struct
import tempfile
import uuid

from resize import MIB, fat_cluster, hardware, require, tool


DATA = 65 * MIB


def publish(f, template, transport, sectors):
    size = f.seek(0, os.SEEK_END)
    require(128*MIB <= sectors*512 <= size-DATA and size <= 1 << 41,
            "Workspace outside the Pi drive.")
    # Stage the FAT boot partition in RAM. Each USB installation gets its
    # own workspace ID, independent of USB port and enumeration order.
    with tempfile.TemporaryDirectory() as tmp, gzip.open(template,"rb") as image:
        mbr=bytearray(image.read(512))
        require(mbr[384:398]==b"NativeOS Pi v1" and transport in ("usb","sd"),"Wrong Pi layout.")
        require(struct.unpack_from("<I", mbr, 470)[0] * 512 == DATA, "Wrong Pi data offset.")
        struct.pack_into("<I", mbr, 474, sectors)
        image.seek(MIB)
        boot=Path(tmp)/"boot.fat"
        with boot.open("wb") as fat:
            for _ in range(64):
                fat.write(image.read(MIB))
        require(boot.stat().st_size==64*MIB,"Missing boot partition.")
        if transport=="usb":
            ident=uuid.uuid4().hex[:16]
            mbr[400:416]=ident.encode()
            tool("mcopy","-oi",boot,"-","::cmdline.txt",stdin="native.workspace=usb-"+ident+"\n")

        def write(block):
            require(block and f.write(block)==len(block),"Short write. Installation incomplete.")

        f.seek(0)
        write(bytes(512))
        f.seek(-33*512,os.SEEK_END)
        write(bytes(33*512))
        f.seek(512)
        write(bytes(MIB-512))
        with boot.open("rb") as fat:
            for _ in range(64):
                write(fat.read(MIB))
        f.flush()
        os.fsync(f.fileno())
        # Address the open disk, even if the original device name is reused.
        data = f"/proc/{os.getpid()}/fd/{f.fileno()}@@{DATA}"
        tool("mformat", "-i", data, "-F", "-v", "NATIVEPI", "-H", DATA//512,
             "-T", sectors, "-c", fat_cluster(sectors, 512), "::")
        tool("mmd", "-i", data, "::workspace")
        os.fsync(f.fileno())
        f.seek(DATA)
        b = f.read(512)
        require(len(b) == 512 and b[71:82] == b"NATIVEPI   " and
                struct.unpack_from("<I", b, 32)[0] == sectors, "Wrong Pi filesystem size.")
        f.seek(0)
        write(mbr)
        f.flush()
        os.fsync(f.fileno())


def install(info, parts, sectors):
    path=info["path"]
    require(hardware(path,pi=True)==(info,parts),"Drive changed. Rescan.")
    with os.fdopen(os.open(path,os.O_RDWR|os.O_EXCL|os.O_NOFOLLOW),"r+b",buffering=0) as f:
        fcntl.flock(f,fcntl.LOCK_EX|fcntl.LOCK_NB)
        dev=os.fstat(f.fileno()).st_rdev
        seq=Path("/sys/dev/block",info["maj:min"],"diskseq")
        require(f"{os.major(dev)}:{os.minor(dev)}"==info["maj:min"] and
                seq.read_text().strip()==info["diskseq"] and
                f.seek(0,os.SEEK_END)==info["size"] and info["size"]>=256*MIB,
                "Drive changed. Rescan.")
        publish(f,"/system/card.gz",info["transport"],sectors)
