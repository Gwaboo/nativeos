"""Apply the same card image used by the offline builder to one chosen Pi drive."""
import fcntl
import gzip
import os
from pathlib import Path
import tempfile
import uuid

from resize import MIB, hardware, require, tool


def publish(f, template, transport):
    # Stage the FAT boot partition in RAM. Each USB installation gets its
    # own workspace ID, independent of USB port and enumeration order.
    with tempfile.TemporaryDirectory() as tmp, gzip.open(template,"rb") as image:
        mbr=bytearray(image.read(512))
        require(mbr[384:398]==b"NativeOS Pi v1" and transport in ("usb","sd"),"Wrong Pi layout.")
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
        for _ in range(128):
            data=image.read(MIB)
            require(len(data)==MIB,"Incomplete Pi workspace.")
            write(data)
        f.flush()
        os.fsync(f.fileno())
        f.seek(0)
        write(mbr)
        f.flush()
        os.fsync(f.fileno())


def install(info, parts):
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
        publish(f,"/system/card.gz",info["transport"])
