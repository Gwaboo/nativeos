#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'if [ -n "${srv:-}" ]; then kill "$srv" 2>/dev/null || true; fi; rm -rf -- "$tmp"' EXIT
gcc -Wall -O2 tun.c ../workspace.c ../fatfs/ff.c "${CARGO_TARGET_DIR:-../build/cargo}/release/liblabconsole.a" -o "$tmp/server"
cd "$tmp"
for key in host good other; do ssh-keygen -q -t ed25519 -f "$key" -N ''; done
python3 - <<'PY'
import base64, pathlib
def get(s):
 n=int.from_bytes(s[:4],'big');return s[4:4+n],s[4+n:]
k=base64.b64decode(b''.join(open("host","rb").readlines()[1:-1]))
assert k.startswith(b'openssh-key-v1\0')
k=k[15:]
for _ in range(3): _,k=get(k)
_,k=get(k[4:]);v,_=get(k)
v=v[8:]
for _ in range(2): _,v=get(v)
raw,_=get(v)
user=base64.b64decode(open("good.pub").read().split()[1])[-32:]
assert len(raw)==64 and len(user)==32
pathlib.Path("keys").write_bytes(raw[:32]+user)
PY
echo "[192.0.2.2]:2222 $(cat host.pub)" > hosts
truncate -s 2G data.img
truncate -s 260M esp.img
mkfs.fat -F32 -s32 -n LABDATA data.img >/dev/null
mkfs.fat -F32 -s1 esp.img >/dev/null
mmd -i data.img ::workspace ::workspace/tests
mmd -i esp.img ::EFI ::EFI/OptiPlexLab
printf fixture > native.efi
mcopy -i esp.img native.efi ::EFI/OptiPlexLab/Native.efi
export LAB_TEST_WORKSPACE="$PWD/data.img" LAB_TEST_ESP="$PWD/esp.img"
printf 'removable-one' >one.txt
printf 'removable-two' >two.txt
truncate -s 32M one.img
truncate -s 64M two.img
mkfs.fat -F16 one.img >/dev/null
mkfs.fat -F32 two.img >/dev/null
mcopy -i one.img one.txt ::sample.txt
mcopy -i two.img two.txt ::sample.txt
sha256sum one.img two.img >usb.hash
export LAB_TEST_USB="$PWD/one.img" LAB_TEST_USB2="$PWD/two.img"
./server < keys &
srv=$!
for i in $(seq 1 40);do test -d /sys/class/net/labtun && break; sleep .05;done
ip addr add 192.0.2.1/24 dev labtun
ip link set labtun up
client(){
 timeout 10 ssh -F /dev/null -T -o BatchMode=yes -o IdentitiesOnly=yes -o StrictHostKeyChecking=yes -o GlobalKnownHostsFile=/dev/null -o UserKnownHostsFile=hosts -p 2222 "$@"
}
client -i good lab@192.0.2.2 status | grep 'OptiPlex'
client -i good lab@192.0.2.2 nvme | grep 'NVMe 15b7:5030'
client -i good lab@192.0.2.2 fs > fsinfo
grep 'Native.efi 268928 bytes CRC32 dd76d266' fsinfo
python3 - <<'PYTEST'
import struct
for label, path in [('Workspace','data.img'),('EFI','esp.img')]:
    with open(path,'rb') as f:
        b = f.read(512)
        sector, cluster, reserved, copies = struct.unpack_from('<HBHB',b,11)
        length, fat = struct.unpack_from('<II',b,32)
        clusters = (length-reserved-copies*fat)//cluster
        f.seek(reserved*sector+8)
        empty = sum((v & 0x0fffffff)==0 for v, in struct.iter_unpack('<I',f.read(4*clusters)))
    expected = f'{label} | {empty*sector*cluster} bytes free / {clusters*sector*cluster} bytes usable'
    assert expected in open('fsinfo').read(), expected
    print(expected)
PYTEST
for pair in 'other lab' 'good wrong';do
 read -r id user <<< "$pair"
 if client -i "$id" "$user@192.0.2.2" status 2>err;then echo "unexpected access";exit 1;fi
 grep -i 'Permission denied' err
done
printf 'help\nnet\nidentify\nclear\nexit\n' | client -i good lab@192.0.2.2 > out
cat out
grep -q 'Goodbye' out
if client -i good lab@192.0.2.2 invalid; then exit 1; else test "$?" = 127;fi
for i in {1..5};do client -i good lab@192.0.2.2 net | grep -q 'RTL8168H';done

client -i good lab@192.0.2.2 'ls /' | grep workspace
client -i good lab@192.0.2.2 'ls /' | grep usb2
client -i good lab@192.0.2.2 'cat /usb/sample.txt' | grep removable-one
client -i good lab@192.0.2.2 'cat /usb2/sample.txt' | grep removable-two
if client -i good lab@192.0.2.2 'write /usb/sample.txt blocked';then exit 1;fi
if client -i good lab@192.0.2.2 'write /usb2/test.txt blocked';then exit 1;fi
client -i good lab@192.0.2.2 'write /efi/EFI/test.txt from-ssh'
client -i good lab@192.0.2.2 'cat /efi/EFI/test.txt' | grep from-ssh
head -c 198113 /dev/urandom > upload.bin
cat >batch <<'BATCH'
pwd
ls /
ls /workspace
ls /efi/EFI
get /usb/sample.txt first.txt
get /usb2/sample.txt second.txt
-put upload.bin /usb2/reject.bin
-rm /usb/sample.txt
-mkdir /usb2/reject
-rename /usb/sample.txt /usb/oops.txt
mkdir /workspace/tests/sub
put upload.bin /workspace/tests/sub/file.bin
get /workspace/tests/sub/file.bin workspace.bin
put upload.bin /efi/EFI/data.bin
get /efi/EFI/data.bin efi.bin
rename /efi/EFI/data.bin /efi/EFI/moved.bin
get /efi/EFI/moved.bin efi2.bin
get /efi/EFI/test.txt text.txt
rm /efi/EFI/moved.bin
rm /efi/EFI/test.txt
rm /workspace/tests/sub/file.bin
rmdir /workspace/tests/sub
bye
BATCH
timeout 30 sftp -F /dev/null -b batch -i good -o BatchMode=yes -o StrictHostKeyChecking=yes -o UserKnownHostsFile=hosts -P 2222 lab@192.0.2.2
cmp one.txt first.txt
cmp two.txt second.txt
sha256sum -c usb.hash
echo 'PASS SSH and SFTP read-only USB mounts FAT16 and FAT32'
cmp upload.bin workspace.bin
cmp upload.bin efi.bin
cmp upload.bin efi2.bin
grep from-ssh text.txt
if client -i good lab@192.0.2.2 'ls /efi/../workspace';then exit 1;fi
client -i good lab@192.0.2.2 'boot list' |grep BootOrder
client -i good lab@192.0.2.2 'boot order 0001 0000' |grep 'BootOrder 0001 0000'
client -i good lab@192.0.2.2 'boot next 0001' |grep 'BootNext 0001'
client -i good lab@192.0.2.2 'boot clear-next' |grep 'BootNext unset'
fsck.fat -n data.img
fsck.fat -n esp.img
echo "PASS dual-volume SFTP round trips, SSH writes and boot commands"
