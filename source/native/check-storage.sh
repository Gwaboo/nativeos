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
cp -r "$s/ntfs" "$s/fatfs" "$d/"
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
        if(u->ready&&u->cls==3&&u->protocol==1)keyboard++;
        if(u->ready&&u->cls==8&&u->capacity==32*1024*1024)disk++;
    }
    if(!keyboard||!disk)stop((const char*)us);
    if(!xc.mode)stop("No USB vector");
    UINT64 hub_end=ticks()+3*hz;
    for(;;){
        usb_service();
        unsigned mouse=0;
        for(unsigned j=0;j<xc.used;j++){
            XSlot *u=xc.slots_used+j;
            if(u->down==1&&u->ready&&u->cls==3&&u->protocol==2)mouse++;
        }
        if(mouse)break;
        UINT64 t=ticks();
        if(t>=hub_end){zero(us,sizeof us);lab_board(10,us,1023);stop((const char*)us);}
        UINT64 wait=usb_delay(t,hub_end-t);
        if(wait){clock_arm(wait);clock_wait(1);clock_arm(0);}
    }
    UINT64 free_usb=available;
    for(unsigned test=0;test<22;test++){
        unsigned op=(test==0||test==21)?0:(test&1)?1:2;
        UINT8 mark=op==0?'?':op==1?'@':'+';
        __asm__ volatile("outb %0,$0xe9"::"a"(mark));
        UINT64 until=ticks()+3*hz,before=usb_irqs;
        for(;;){
            usb_service();
            int key=0,ready=0;
            for(unsigned i=0;i<xc.used;i++){
                XSlot *u=xc.slots_used+i;
                if(u->cls==3&&u->protocol==1&&u->ready){key+=u->keys;ready++;}
            }
            if((!op&&key)||(op==1&&!ready)||(op==2&&ready))break;
            UINT64 t=ticks();
            if(t>=until){
                zero(us,sizeof us);lab_board(10,us,1023);stop((const char*)us);
            }
            UINT64 wait=usb_delay(t,until-t);
            if(wait){clock_arm(wait);clock_wait(1);clock_arm(0);}
        }
        if(usb_irqs==before)stop("No USB IRQ wake");
        if(op==1&&available!=free_usb+5)stop("USB slot not released");
        if(op==2&&available!=free_usb)stop("USB DMA leak");
    }
    if(xc.removed!=10||xc.quarantined||xc.attached!=15)stop("Slot counts");
    __asm__ volatile("outb %0,$0xe9"::"a"((UINT8)'%'));
    UINT64 m_end=ticks()+3*hz;
    while(!panel.pointer||panel.mx==(int)screen.width/2){
        UINT64 t=ticks();
        if(t>=m_end)stop("Mouse motion failed");
        clock_arm(m_end-t);clock_wait(1);clock_arm(0);usb_service();
    }
    unsigned uf=0,ud=0;UINT8 ub[7]={0};
    cp(ub,(const UINT8*)"NVMEOK",7);
    if(!usb_disk[0]||usb_volume_type(0)!=4||ws_open("/usb/proof.txt",26,&uf)||
       ws_io(uf,1,0,ub,7,&ud)||ud!=7||ws_close(uf)||ws_open("/usb/proof.txt",1,&uf)||
       ws_io(uf,0,0,ub,7,&ud)||ud!=7||!eq(ub,(const UINT8*)"NVMEOK",7)||
       ws_close(uf)||ws_open("/usb/write.bin",26,&uf)||usb_eject(0)||
       ws_io(uf,1,0,ub,7,&ud)||ud!=7||ws_close(uf))stop("USB FAT write or protection");
    extern int ws_audit(unsigned,unsigned*);
    unsigned audit[8]={0};
    if(!ws_audit(0,audit)||audit[0]!=2||audit[2])stop("exFAT allocation check");
    unsigned other=0;
    if(!usb_disk[1]||ws_open("/usb2",64,&other)||!ws_open("/usb2/proof.txt",26,&uf))
        stop("USB second mount");
    if(ws_open("/usb/proof.txt",1,&uf))stop("USB initial open");
    for(unsigned phase=0;phase<4;phase++){
        UINT8 mark=(const UINT8[]){'~','^','<','>'}[phase];
        __asm__ volatile("outb %0,$0xe9"::"a"(mark));
        UINT64 deadline=ticks()+4*hz;
        for(;;){
            usb_service();
            int mouse=0;
            for(unsigned i=0;i<xc.used;i++){
                XSlot *u=xc.slots_used+i;
                if(u->down==1&&u->ready&&u->cls==3&&u->protocol==2)mouse++;
            }
            if(phase==0&&!mouse&&!panel.pointer)break;
            if(phase==1&&mouse)break;
            if(phase==2&&!usb_disk[0])break;
            if(phase==3&&usb_disk[0])break;
            UINT64 t=ticks();
            if(t>=deadline){
                zero(us,sizeof us);lab_board(10,us,1023);stop((const char*)us);
            }
            UINT64 delay=usb_delay(t,deadline-t);
            if(delay){clock_arm(delay);clock_wait(1);clock_arm(0);}
        }
    }
    if(!ws_io(uf,0,0,ub,7,&ud)||!ws_close(uf))stop("Stale USB file handle");
    if(ws_open("/usb/proof.txt",1,&uf)||ws_io(uf,0,0,ub,7,&ud)||
       ud!=7||!eq(ub,(const UINT8*)"NVMEOK",7)||ws_close(uf)||
       xc.quarantined||usb_volume_type(0)!=5)stop("USB NTFS remount");
    if(ws_open("/usb/retained.bin",26,&uf)||ws_io(uf,1,0,ub,7,&ud)||ud!=7||
       ws_close(uf))stop("USB NTFS write");
    extern int ws_next(unsigned,char*,unsigned*);
    char uname[256];unsigned attrs[3];
    if(ws_next(other,uname,attrs)||ws_close(other)||ws_open("/usb2/second.txt",1,&uf)||
       ws_io(uf,0,0,ub,7,&ud)||ud!=7||!eq(ub,(const UINT8*)"SECOND!",7)||ws_close(uf))
        stop("Other USB mount changed");
    if(!usb_eject(0)||available!=free_usb||!ws_open("/usb/proof.txt",1,&uf))stop("Eject");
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
truncate -s 32M "$d/second.img"
mkfs.fat -F16 "$d/second.img" >/dev/null
printf 'NVMEOK\0' >"$d/expected"
mcopy -i "$d/second.img" "$d/expected" ::proof.txt
truncate -s 64M "$d/ex.img"
mkfs.exfat "$d/ex.img" >/dev/null
# Two non-overlapping MBR partitions with an adjacent canary.
python3 - <<'PART'
from pathlib import Path
import os,struct
p=Path(os.environ["LAB_TEST_DIR"])
b=bytearray(512);b[510:]=b'\x55\xaa'
for j,(kind,base,n) in enumerate([(7,2048,131072),(239,133120,2048)]):
    struct.pack_into('<B3xII',b,450+j*16,kind,base,n)
with (p/'usb.img').open('wb') as f:
    f.write(b);f.seek(1048576);f.write((p/'ex.img').read_bytes());f.write(b'X'*1048576)
PART
truncate -s 64M "$d/nt.img"
mkntfs -FQ -s 512 "$d/nt.img" >/dev/null 2>&1
ntfscp -f "$d/nt.img" "$d/expected" /proof.txt
truncate -s 66M "$d/next.img"
sgdisk -o -n 1:2048:+64M -t 1:0700 "$d/next.img" >/dev/null
dd if="$d/nt.img" of="$d/next.img" bs=1M seek=1 conv=notrunc status=none
printf 'SECOND!' >"$d/fixture"
mcopy -i "$d/second.img" "$d/fixture" ::second.txt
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
for i in $(seq 1 260);do
count=$(wc -c <"$d/debug")
if [ "$count" -gt "$sent" ];then
  case "$(tail -c1 "$d/debug")" in
    '~') echo "device_del mouse";;
    '^') echo "device_add usb-mouse,id=mouse,bus=x.0,port=3.1";;
    '<') echo "device_del drive1";;
    '>') echo "device_add usb-storage,id=drive2,drive=next,bus=x.0,port=2";;
    '%') echo "mouse_move 20 10";;
    '?') echo "sendkey f1";;
    '@') echo "device_del keyboard";;
    '+') echo "device_add usb-kbd,id=keyboard,bus=x.0,port=1";;
  esac
  sent=$count
fi
grep -q '[!A-Z]' "$d/debug" && break; sleep .09;done
echo "screendump $d/screen.ppm"; sleep .3; echo quit
} | qemu-system-x86_64 -L "$QEMU_DATA" -machine q35 -smp 4,cores=4,threads=1,sockets=1 -accel tcg -m 384 -no-reboot -nic none \
-drive if=pflash,unit=0,format=raw,readonly=on,file="$OVMF_CODE" \
-drive if=pflash,unit=1,format=raw,file="$d/vars.fd" \
-drive if=none,format=raw,id=int,file="$d/hd.img" -device nvme,drive=int,serial=TestOnly,addr=7,bootindex=1 \
-device qemu-xhci,addr=5,id=x -device usb-kbd,id=keyboard,bus=x.0,port=1 -drive if=none,file="$d/usb.img",id=stick,format=raw \
-drive if=none,file="$d/second.img",id=second,format=raw,readonly=on -device usb-storage,id=drive3,drive=second,bus=x.0,port=4 \
-drive if=none,file="$d/next.img",id=next,format=raw -device usb-hub,id=hub,bus=x.0,port=3 -device usb-mouse,id=mouse,bus=x.0,port=3.1 -device usb-storage,id=drive1,drive=stick,bus=x.0,port=2 -display none -serial file:"$d/log" -debugcon file:"$d/debug" -monitor stdio >"$d/mon" 2>&1 || { tail -c 240 "$d/mon";exit 1; }
tail -c 180 "$d/log"; echo;cat "$d/debug";echo
python3 - <<'PY'
from pathlib import Path
import zlib,os
b=Path("source/native/build/native.efi").read_bytes()
n=[int(x,16) for x in (Path(os.environ["LAB_TEST_DIR"])/"debug").read_text().lstrip("?@+%~^<>").partition("!")[0].split()[:16]]
print(n)
assert len(n)==16 and n[0]==20 and n[1]==0 and n[12]==len(b) and n[14]==zlib.crc32(b)
print("PASS relocated NVMe controller, MSI-X delivery, DMA32 and normal pages")
print("PASS 10 keyboard disconnect/reconnect cycles with actual IRQ wakes and DMA reclamation")
print("PASS external USB hub child enumeration and mouse unplug/reconnect")
print("PASS USB mouse movement and visible cursor")
print("PASS two USB mounts, preserved open directory across replacement")
print("PASS USB MBR exFAT and GPT NTFS read/write/flush, eject, read-only guard, replacement disk and stale handle rejection")
print("PASS xHCI command ring, HID F1 key and USB BOT READ CAPACITY")
print("PASS timers on 4 CPUs, HLT wake and simulated Ethernet interrupt delivery")
print("PASS concurrent AP jobs, speed change, stops and timed completion")
print("PASS post-EBS NVMe GPT FAT32 Native CRC32 %08x"%n[14])
PY

dd if="$d/usb.img" of="$d/after.ex" bs=1M skip=1 count=64 status=none
fsck.exfat -n "$d/after.ex"
tail -c 1048576 "$d/usb.img" | python3 -c 'import sys;assert sys.stdin.buffer.read()==b"X"*1048576'
dd if="$d/next.img" of="$d/after.nt" bs=1M skip=1 count=64 status=none
ntfsfix -n "$d/after.nt"
ntfscat "$d/after.nt" /retained.bin | cmp - "$d/expected"
echo 'PASS independent readback and adjacent partition unchanged'
