"""Exercise the shared desktop through a real ARM64 guest and its UART."""
import json, os, shutil, socket, subprocess, tempfile, threading, time
from pathlib import Path
from PIL import Image, ImageChops

out=Path("build/pi").resolve()
def run(tmp, card, expect, hid=None, extended=False):
    log=Path(tmp)/"serial.log"
    log.write_text("")
    opt=[] if not card else ["-drive",f"if=sd,format=raw,file={card}"]
    opt+=["-nic","user,id=lan,restrict=on" if extended else "none"]
    if extended:
        stick=Path(tmp)/"usb.fat"
        subprocess.run(["mkfs.fat","-C","-F16",str(stick),"16384"],check=True,stdout=subprocess.DEVNULL)
        opt+=["-drive",f"if=none,file={stick},id=stick,format=raw,readonly=on",
              "-device","qemu-xhci,id=x,bus=pcie.1,msi=off,msix=off",
              "-device","usb-kbd,id=k,bus=x.0","-device","usb-mouse,id=m,bus=x.0",
              "-device","usb-storage,drive=stick,bus=x.0"]
    elif hid:opt+=["-device",f"usb-{hid},bus=usb-bus.0,port=1,id=hid"]
    with subprocess.Popen(["qemu-system-aarch64","-M","raspi4b","-kernel",Path(tmp)/"kernel8.img",
        "-dtb",Path(tmp)/"qemu.dtb",*opt,"-display","none","-chardev",f"socket,id=uart,path={tmp}/uart,server=on,wait=on,logfile={log}",
        "-serial","chardev:uart",
        "-qmp","stdio","-no-reboot"],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as vm:
        try:
            uart=socket.socket(socket.AF_UNIX)
            def q(cmd, **args):
                print(json.dumps(dict(execute=cmd,arguments=args)),file=vm.stdin,flush=True)
                for line in vm.stdout:
                    response=json.loads(line)
                    if "error" in response: raise RuntimeError(response)
                    if "return" in response: return response["return"]
                raise RuntimeError("VM stopped")
            for _ in range(100):
                try:
                    uart.connect(tmp+"/uart")
                    break
                except (FileNotFoundError,ConnectionRefusedError):time.sleep(.03)
            # Drain the UART as the log is written. QEMU can otherwise block on
            # the socket during repeated cable and device changes.
            def drain():
                try:
                    while uart.recv(4096):pass
                except ConnectionError:pass
            threading.Thread(target=drain,daemon=True).start()
            assert "QMP" in json.loads(vm.stdout.readline())
            q("qmp_capabilities")
            for _ in range(200):
                data=log.read_text(errors="replace") if log.exists() else ""
                if "Desktop ready" in data:break
                time.sleep(.1)
            print(data)
            assert expect in data and "Desktop ready" in data and "offscreen" not in data
            def wait_for(phrase,count=1):
                for _ in range(120):
                    if log.read_text().count(phrase)>=count:return
                    time.sleep(.05)
                raise AssertionError((phrase,log.read_text()))
            if extended:
                wait_for("PCIe xHCI detected")
                wait_for("Thermal sensor ready")
                print("PASS PCIe xHCI discovery and thermal sensor")
                wait_for("Ethernet DHCP bound")
                # Two DHCP replies per lease. Cross both 32-entry ring boundaries.
                for i in range(1,18):
                    q("set_link",name="lan",up=False)
                    wait_for("Ethernet link down",i)
                    q("set_link",name="lan",up=True)
                    wait_for("Ethernet DHCP bound",i+1)
                print("PASS GENET DHCP, 17 cable cycles and DMA ring wrap")
            def snap(name,keys=b""):
                if keys:uart.sendall(keys)
                time.sleep(.5)
                path=out/(name+".png")
                q("screendump",filename=str(path),format="png")
                with Image.open(path) as im:return im.convert("RGB")
            if extended:
                wait_for("xHCI online")
                wait_for("USB storage mounted")
                print("PASS read-only xHCI FAT volume mounted")
                wait_for("xHCI mouse ready")
                wait_for("xHCI keyboard ready")
                q("device_del",id="k")
                time.sleep(.4)
                q("device_add",driver="usb-kbd",id="replacement",bus="x.0")
                wait_for("xHCI keyboard ready",2)
                print("PASS xHCI keyboard unplug and reattach")
            elif hid:
                prompt="USB keyboard ready" if hid=="kbd" else "USB mouse ready"
                wait_for(prompt)
            def send(keys):
                for key in keys:
                    q("human-monitor-command",**{"command-line":"sendkey "+key+" 40"})
                    time.sleep(.15)
            desktop=snap("desktop")
            if extended:
                q("human-monitor-command",**{"command-line":"mouse_move 60 20"})
                mouse=snap("xhci-pointer")
                w,h=desktop.size
                assert ImageChops.difference(desktop,mouse).crop((w//2-10,h//2-10,w//2+130,h//2+80)).getbbox()
                print("PASS xHCI pointer")
            if hid=="mouse":
                q("human-monitor-command",**{"command-line":"mouse_move 60 20"})
                mouse=snap("mouse")
                assert ImageChops.difference(desktop,mouse).crop((0,0,320,200)).getbbox()
                print("PASS USB pointer")
                return
            if hid:send(["f7"])
            note=snap("notepad",b"" if hid else b"\x07")
            if hid:send("hello")
            edit=snap("edit",b"" if hid else b"hello")
            assert ImageChops.difference(note,desktop).getbbox(),"F7 did not open Notepad"
            assert ImageChops.difference(edit,note).getbbox(),"Text did not change"
            if hid:send(["ctrl-s","ret"])
            snap("saved",b"" if hid else b"\x13\r")
            print("PASS Notepad input through", "USB" if hid else "UART")
        finally:
            vm.terminate()
            try:vm.wait(3)
            except subprocess.TimeoutExpired:
                vm.kill()
                vm.wait()
            uart.close()
with tempfile.TemporaryDirectory() as tmp:
    tree=Path(tmp)/"qemu.dtb"
    boot=f"{out / 'NativeOS-Pi4.img'}@@{1<<20}"
    subprocess.run(["mcopy","-i",boot,"::bcm2711-rpi-4-b.dtb",tree],check=True)
    subprocess.run(["mcopy","-i",boot,"::kernel8.img",Path(tmp)/"kernel8.img"],check=True)
    # The emulator wires its card to the original SDHCI, not EMMC2.
    subprocess.run(["fdtput","-t","s",tree,"/aliases","mmc0","/soc/mmc@7e300000"],check=True)
    run(tmp,None,"RAM workspace ready")
    card=Path(tmp)/"card.img"
    shutil.copyfile(out/"NativeOS-Pi4.img",card)
    subprocess.run(["fdtput","-t","s",tree,"/soc/usb@7e980000","status","okay"],check=True)
    run(tmp,None,"RAM workspace ready","mouse")
    # A plausible FAT32 layout without our marker must stay untouched.
    with card.open("r+b") as f:
        f.seek(384)
        f.write(b"X")
    run(tmp,card,"RAM workspace ready")
    disk=f"{card}@@{65<<20}"
    directory=subprocess.check_output(["mdir","-i",disk,"::workspace"])
    assert b"Documents" not in directory and b"Untitled" not in directory
    print("PASS unrecognised card stayed unmounted")
    shutil.copyfile(out/"NativeOS-Pi4.img",card)
    extended=os.getenv("PI_TEST_EXTENDED")=="1"
    if extended:run(tmp,None,"RAM workspace ready","kbd")
    run(tmp,card,"SD workspace ready","kbd",extended)
    text=subprocess.check_output(["mtype","-i",disk,"::workspace/Documents/Untitled.txt"])
    assert text==b"hello",text
    print("PASS file saved to the emulated microSD card")
