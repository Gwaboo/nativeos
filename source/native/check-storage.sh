#!/bin/bash
# Run the parser under sanitizers and boot an instrumented copy on emulated
# NVMe. Only synthetic media in a private temporary directory is used.
set -eu
cd "$(dirname "$0")/../.."
: "${OVMF_CODE:=/usr/share/OVMF/OVMF_CODE_4M.fd}"
: "${OVMF_VARS:=/usr/share/OVMF/OVMF_VARS_4M.fd}"
: "${QEMU_DATA:=/usr/share/qemu}"
test -r "$OVMF_CODE" && test -r "$OVMF_VARS" || { echo 'Missing OVMF'; exit 1; }
s=source/native
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
d="$tmp/native"
export LAB_TEST_DIR="$d"
cp -r source/display "$tmp/display"
mkdir -p "$d/console" "$d/build"
cp "$s/"{*.c,*.h,*.S,worker.ld,build.sh} "$d/"
cp -r "$s/console/"{Cargo.lock,Cargo.toml,src,vendor} "$d/console/"
cp -r "$s/fatfs" "$d/"
python3 - <<'PY'
from pathlib import Path
import os
d=Path(os.environ['LAB_TEST_DIR'])
p=d/'native.c'
s=p.read_text().replace('speed_init(0);','speed_init(1);').replace('    startnic();',r'''
    extern int ws_open(const char*,unsigned,unsigned*);
    extern int ws_close(unsigned);
    extern int ws_io(unsigned,int,uint64_t,uint8_t*,unsigned,unsigned*);
    if(!pci_device(nv.pci)||nv.pci!=0x80003800)stop("PCI location");
    UINT8 us[1024]={0};
    lab_board(11,us,1023);
    unsigned keyboard=0,disk=0;
    for(unsigned i=0;i<xc.used;i++){
        XSlot *u=xc.slots_used+i;
        if(u->ready&&u->cls==3)keyboard++;
        if(u->ready&&u->cls==8&&u->capacity==32*1024*1024)disk++;
    }
    if(!keyboard||!disk)stop((const char*)us);
    __asm__ volatile("outb %0,$0xe9"::"a"((UINT8)'?'));
    UINT64 startkey=ticks();int hit=0;
    while(!hit&&ticks()-startkey<3*hz){
        usb_service();
        for(unsigned i=0;i<xc.used;i++)hit|=xc.slots_used[i].keys;
    }
    if(!hit)stop("USB keyboard event missing");
    usb_quiesce();
    if(!memory_check())stop("Memory test failed");
    if(!nv_irq_mode)stop("Missing vector");
    unsigned h=0,done=0;
    UINT8 payload[7]={'N','V','M','E','O','K',0},readback[7]={0};
    if(ws_open("/efi/EFI/NVTest.txt",26,&h) ||
       ws_io(h,1,0,payload,7,&done) || done!=7 || ws_close(h) ||
       ws_open("/efi/EFI/NVTest.txt",1,&h) ||
       ws_io(h,0,0,readback,7,&done) || done!=7 ||
       ws_close(h) || !eq(payload,readback,7))stop("NVMe write test failed");
    if(!nv_irqs)stop(nv_sleeps?"No NVMe interrupts":"No NVMe sleeps");
    if(!nv_irq_mode)stop("NVMe IRQ timeout");
    if(speed_confirmed(31)!=4 || !speed_all(12)||speed_confirmed(12)!=4||
       !speed_all(31)||speed_confirmed(31)!=4){
        __asm__ volatile("outb %0,$0xe9"::"a"((UINT8)('A'+speed_ready+2*!!speed_pages[2]+4*speed_confirmed(31))));
        stop("CPU shared request failed");
    }
    uint64_t result[9]={0};
    #define CHECKJOB(cond) do{if(!(cond)){ \
        const char *hx="0123456789abcdef"; \
        UINT32 values[12]={__LINE__,result[1],result[2],result[4],result[5],(UINT32)hz, \
          speed_pages[0][0x284/4],speed_pages[0][0x344/4],speed_pages[1][0x284/4],speed_pages[1][0x344/4],speed_pages[2][0x284/4],speed_pages[2][0x344/4]}; \
        for(unsigned u=0;u<12;u++){for(int j=7;j>=0;j--)__asm__ volatile("outb %0,$0xe9"::"a"(hx[(values[u]>>(j*4))&15])); \
        __asm__ volatile("outb %0,$0xe9"::"a"((UINT8)' '));} \
        __asm__ volatile("outb %0,$0xe9"::"a"((UINT8)'!'));stop("Job test failed");}}while(0)
    CHECKJOB(clock_ready&&clock_irqs);
    for(unsigned j=0;j<3;j++)CHECKJOB(speed_pages[j][0x220/4]>0);
    UINT64 irq_before=clock_irqs;clock_arm(hz/500);clock_wait(1);
    CHECKJOB(clock_irqs>irq_before);
    UINT32 target=cpu_leaf(1,0).b>>24;
    (void)target;
    if(wide_apic)apic_write(0x3f0,VECTOR_ETHER);
    else apic_write(0x300,(1u<<18)|VECTOR_ETHER);
    clock_arm(hz/100);clock_wait(1);clock_arm(0);
    CHECKJOB(ether_irqs>0);
    CHECKJOB(!lab_core(0,1,result)&&!lab_core(4,0,result));
    for(unsigned k=1;k<=3;k++)
        CHECKJOB(lab_core(k,k,result)==1&&result[2]==k&&result[4]>0);
    CHECKJOB(lab_core(1,2,result)==-1&&speed_all(15));
    waitms(30);
    for(unsigned k=1;k<=2;k++){
        CHECKJOB(lab_core(k,0,result)==1&&result[4]>1024);
        CHECKJOB(lab_core(k,4,result)==1&&result[2]==0);
    }
    waitms(1100);
    CHECKJOB(lab_core(3,0,result)==1&&!result[2]&&result[5]>=hz);
    CHECKJOB(speed_pages[2][0x220/4]>=2);
    if(turbo_state!=TURBO_SKIPPED)stop("Unexpected VM Turbo change");
    uint64_t sample[12]={0};
    uint8_t model[48]={0};
    if(!lab_telemetry(0,sample,model)||!sample[6]||
       lab_telemetry(1,sample,model)||
       !lab_telemetry(2,sample,model)||!sample[2]||sample[5]<sample[3])
        stop("VM telemetry failed");
    const char *ht="0123456789abcdef";
    UINT32 info[16]={0};lab_storage(info);
    for(int j=0;j<16;j++){
        for(int i=7;i>=0;i--)__asm__ volatile("outb %0,$0xe9"::"a"(ht[(info[j]>>(i*4))&15]));
        __asm__ volatile("outb %0,$0xe9"::"a"((UINT8)' '));
    }
    __asm__ volatile("outb %0,$0xe9"::"a"((UINT8)'!'));
    startnic();''')
s=s.replace('note(why);','for(const char *a=why;*a;a++)__asm__ volatile("outb %0,$0xe9"::"a"(*a));note(why);')
p.write_text(s)
PY
bash "$d/build.sh" 2>"$d/buildlog" || { tail -14 "$d/buildlog";exit 1; }
truncate -s 32M "$d/usb.img"
truncate -s 288M "$d/hd.img"
sgdisk -o -n 1:2048:+260M -t 1:ef00 -u 1:8f9ce0f0-9a59-4cd9-8753-8f08b062098a "$d/hd.img" >"$d/sglog"
truncate -s 260M "$d/fs.img"
mkfs.fat -F32 -s 1 "$d/fs.img" >/dev/null
hd="$d/fs.img"
mmd -i "$hd" ::EFI ::EFI/BOOT ::EFI/OptiPlexLab
mcopy -i "$hd" "$d/build/native.efi" ::EFI/BOOT/BOOTX64.EFI
mcopy -i "$hd" source/menu/build/{Motion.bin,menu.efi} ::EFI/OptiPlexLab/
mcopy -i "$hd" "$s/build/native.efi" ::EFI/OptiPlexLab/Native.efi
dd if="$hd" of="$d/hd.img" bs=1M seek=1 conv=notrunc,sparse status=none
gcc -Wall -Wextra -Werror -O2 -g -fsanitize=address,undefined -no-pie "$s/volume_test.c" -o "$d/voltest"
"$d/voltest" "$d/hd.img" 512
cp "$OVMF_VARS" "$d/vars.fd"
: >"$d/debug"
{
sent=0
for i in $(seq 1 170);do
if [ "$sent" = 0 ] && grep -q '?' "$d/debug";then echo "sendkey f1";sent=1;fi
grep -q '[!A-Z]' "$d/debug" && break; sleep .15;done
echo "screendump $d/screen.ppm"; sleep .3; echo quit
} | qemu-system-x86_64 -L "$QEMU_DATA" -machine q35 -smp 4,cores=4,threads=1,sockets=1 -accel tcg -m 384 -no-reboot -nic none \
-drive if=pflash,unit=0,format=raw,readonly=on,file="$OVMF_CODE" \
-drive if=pflash,unit=1,format=raw,file="$d/vars.fd" \
-drive if=none,format=raw,id=int,file="$d/hd.img" -device nvme,drive=int,serial=TestOnly,addr=7,bootindex=1 \
-device qemu-xhci,addr=5,id=x -device usb-kbd,bus=x.0 -drive if=none,file="$d/usb.img",id=stick,format=raw \
-device usb-storage,drive=stick,bus=x.0 -display none -serial file:"$d/log" -debugcon file:"$d/debug" -monitor stdio >"$d/mon" 2>&1 || { tail -c 240 "$d/mon";exit 1; }
tail -c 180 "$d/log"; echo;cat "$d/debug";echo
python3 - <<'PY'
from pathlib import Path
import zlib,os
b=Path("source/native/build/native.efi").read_bytes()
n=[int(x,16) for x in (Path(os.environ["LAB_TEST_DIR"])/"debug").read_text().replace("?","").partition("!")[0].split()[:16]]
print(n)
assert len(n)==16 and n[0]==20 and n[1]==0 and n[12]==len(b) and n[14]==zlib.crc32(b)
print("PASS relocated NVMe controller, MSI-X delivery, DMA32 and normal pages")
print("PASS xHCI command ring, HID F1 key and USB BOT READ CAPACITY")
print("PASS timers on 4 CPUs, HLT wake and simulated Ethernet interrupt delivery")
print("PASS concurrent AP jobs, speed change, stops and timed completion")
print("PASS post-EBS NVMe GPT FAT32 Native CRC32 %08x"%n[14])
PY
