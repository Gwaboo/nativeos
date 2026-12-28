#!/bin/bash
# Drive the unmodified image with an emulated USB keyboard. No host media.
set -eu
cd "$(dirname "$0")"
: "${OVMF_CODE:=/usr/share/OVMF/OVMF_CODE_4M.fd}" "${OVMF_VARS:=/usr/share/OVMF/OVMF_VARS_4M.fd}" "${QEMU_DATA:=/usr/share/qemu}"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
cp "$OVMF_VARS" "$tmp/vars.fd"
truncate -s 64M "$tmp/boot.img"
mkfs.fat -F32 "$tmp/boot.img" >/dev/null
mmd -i "$tmp/boot.img" ::EFI ::EFI/BOOT
mcopy -i "$tmp/boot.img" build/native.efi ::EFI/BOOT/BOOTX64.EFI
python3 - "$tmp" "$OVMF_CODE" "$QEMU_DATA" <<'PY'
import json,subprocess,sys,time
root,code,data=sys.argv[1:]
q=subprocess.Popen(["qemu-system-x86_64","-L",data,"-machine","q35","-accel","tcg","-cpu","max",
    "-smp","4","-m","384","-nic","none","-display","none","-serial","none","-no-reboot",
    "-drive",f"if=pflash,unit=0,format=raw,readonly=on,file={code}",
    "-drive",f"if=pflash,unit=1,format=raw,file={root}/vars.fd",
    "-drive",f"if=none,format=raw,file={root}/boot.img,id=boot",
    "-device","nvme,drive=boot,serial=PowerTest,bootindex=1",
    "-device","qemu-xhci,id=x","-device","usb-kbd,bus=x.0,port=1",
    "-qmp","stdio"],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
def command(name,**args):
    q.stdin.write(json.dumps(dict(execute=name,arguments=args))+"\n")
    q.stdin.flush()
    while True:
        reply=json.loads(q.stdout.readline())
        if "error" in reply: raise RuntimeError(reply)
        if "return" in reply: return reply["return"]
def key(name):
    command("human-monitor-command",**{"command-line":"sendkey "+name+" 60"})
    time.sleep(.3)
try:
    assert "QMP" in json.loads(q.stdout.readline())
    command("qmp_capabilities")
    time.sleep(9)
    # The first Enter on the dialog must cancel.
    for k in ("meta_l","end","ret","ret"):key(k)
    time.sleep(.6)
    assert q.poll() is None
    for k in ("meta_r","end","ret","right","ret"):key(k)
    try:
        assert q.wait(12)==0
    except subprocess.TimeoutExpired:
        command("screendump",filename="build/power-failure.ppm")
        raise
    events=[json.loads(line) for line in q.stdout]
    assert any(e.get("event")=="SHUTDOWN" and e["data"]["reason"]=="guest-shutdown" for e in events),events
    print("PASS Windows keys, default cancel, confirmed Shut down and QEMU guest power off")
finally:
    if q.poll() is None:q.kill()
    q.wait()
PY
