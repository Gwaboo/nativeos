// Firmware inventory fixtures. The handles and addresses are synthetic.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <efi.h>
#include <efilib.h>
#include "../../../display/gop.h"
#include "drivers/gpu/firmware.h"

typedef struct {
    EFI_GRAPHICS_OUTPUT_PROTOCOL gop;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION info;
    EFI_EDID_ACTIVE_PROTOCOL active;
} Monitor;
static Monitor monitor[12];
static EFI_HANDLE handles[12];
static UINTN count;
static unsigned freed;
static EFI_GUID active_guid=EFI_EDID_ACTIVE_PROTOCOL_GUID;
EFI_GUID GraphicsOutputProtocol=EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
static EFI_STATUS EFIAPI enumerate(EFI_LOCATE_SEARCH_TYPE type,EFI_GUID *guid,
    VOID *key,UINTN *n,EFI_HANDLE **list){
    assert(type==ByProtocol&&guid==&GraphicsOutputProtocol&&!key);
    if(!count)return EFI_NOT_FOUND;
    *n=count;*list=handles;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI protocol(EFI_HANDLE handle,EFI_GUID *guid,VOID **out){
    Monitor *m=handle;
    if(!m)return EFI_NOT_FOUND;
    if(guid==&GraphicsOutputProtocol)*out=&m->gop;
    else{
        assert(!memcmp(guid,&active_guid,sizeof active_guid));
        if(!m->active.Edid)return EFI_NOT_FOUND;
        *out=&m->active;
    }
    return EFI_SUCCESS;
}
void FreePool(void *p){assert(p==handles);freed++;}
static EFI_BOOT_SERVICES services={.HandleProtocol=protocol,.LocateHandleBuffer=enumerate};
static EFI_SYSTEM_TABLE system_table={.ConsoleOutHandle=monitor+1};
EFI_BOOT_SERVICES *BS=&services;
EFI_SYSTEM_TABLE *ST=&system_table;

static void init_monitor(unsigned i,uint64_t base){
    Monitor *m=monitor+i;
    m->info=(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION){
        .HorizontalResolution=1920,.VerticalResolution=1080,.PixelsPerScanLine=1920,
        .PixelFormat=PixelBlueGreenRedReserved8BitPerColor};
    m->mode=(EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE){1,0,&m->info,sizeof m->info,base,8<<20};
    m->gop.Mode=&m->mode;
    handles[i]=m;
}
static void checksum(uint8_t *e){
    unsigned sum=0;
    for(unsigned j=0;j<127;j++)sum+=e[j];
    e[127]=(uint8_t)-sum;
}
static const uint8_t timing[18]={
    0x02,0x3a,0x80,0x18,0x71,0x38,0x2d,0x40,0x58,0x2c,0x45,0x00,0,0,0,0,0,0x1e
};
int main(void){
    uint8_t e[256]={0,255,255,255,255,255,255,0,[18]=1,[19]=4,[75]=0xfc};
    memcpy(e+54,timing,sizeof timing);
    memcpy(e+77,"Test panel  \n",13);
    checksum(e);
    for(unsigned i=0;i<12;i++)init_monitor(i,0x80000000ULL+(i<<23));
    Monitor *p=monitor+1;
    p->active=(EFI_EDID_ACTIVE_PROTOCOL){128,e};
    assert(screen_open(640,360));
    gpu_firmware();
    assert(gpu_count==1&&gpu_fb[0].bytes==8<<20&&gpu_fb[0].mode.pixels==screen.pixels&&!freed);
    count=6;
    init_monitor(2,p->mode.FrameBufferBase);
    init_monitor(3,p->mode.FrameBufferBase+4096);
    monitor[4].info.PixelFormat=PixelBltOnly;
    monitor[5].mode.FrameBufferBase=UINT64_MAX-4095;
    gpu_firmware();
    assert(gpu_count==2&&gpu_fb[0].mode.pixels==screen.pixels&&freed==1);
    assert(gpu_fb[0].hz==60&&!strcmp(gpu_fb[0].name,"Test panel"));
    assert(gpu_timings[0].count==1&&gpu_timings[0].mode[0].clock_khz==148500);
    assert(!gpu_timings[1].count);
    assert((uintptr_t)gpu_fb[1].mode.pixels==0x80000000&&!gpu_fb[1].hz);
    e[77]='X';
    assert(gpu_fb[0].name[0]=='T'); // no reference into firmware memory
    gpu_firmware();
    assert(!gpu_fb[0].hz&&!gpu_fb[0].name[0]&&!gpu_timings[0].count);
    e[77]='T';checksum(e);
    monitor[2].active=p->active;
    gpu_firmware();
    assert(gpu_count==2&&!gpu_fb[0].name[0]&&!gpu_fb[0].hz&&!gpu_timings[0].count);
    monitor[2].active.Edid=NULL;
    count=12;
    gpu_firmware();
    assert(gpu_count==8&&gpu_fb[0].hz==60&&freed==4);
    puts("PASS primary-first GOP inventory, aliases, overlap, BLT-only, bounds and independent EDID");

    // Separate monitors of the same resolution can advertise different rates.
    uint8_t other[128];memcpy(other,e,sizeof other);
    other[54]=0x02;other[55]=0x3a;
    other[57]=0xd0;other[58]=0x72; // 720 horizontal blanking pixels
    other[62]=16;other[65]=0x80;   // front porch 528, yielding 50 Hz
    other[77]='R';checksum(other);
    monitor[0].active=(EFI_EDID_ACTIVE_PROTOCOL){sizeof other,other};
    gpu_firmware();
    assert(gpu_timings[0].count==1&&gpu_timings[1].count==1);
    assert(gpu_fb[0].hz==60&&gpu_fb[1].hz==50&&gpu_fb[1].name[0]=='R');
    assert(gpu_timings[0].mode[0].htotal==2200&&gpu_timings[1].mode[0].htotal==2640);
    other[77]=0;
    assert(gpu_fb[1].name[0]=='R');
    gpu_firmware();
    assert(!gpu_timings[1].count&&!gpu_fb[1].hz&&gpu_timings[0].count==1);
    monitor[0].active.Edid=NULL;
    puts("PASS independent mode inventories across same-size GOP outputs");

    // Interlaced, mismatched, invalid sync, then conflicting progressive rates.
    const unsigned bad[][2]={{17,0x9e},{2,0x81},{9,0},{4,0x70}};
    for(unsigned i=0;i<sizeof bad/sizeof bad[0];i++){
        memcpy(e+54,timing,18);
        e[54+bad[i][0]]=bad[i][1];checksum(e);
        gpu_firmware();assert(!gpu_fb[0].hz&&!gpu_fb[0].name[0]);
    }
    memcpy(e+54,timing,18);
    e[126]=1;checksum(e);
    gpu_firmware();assert(!gpu_fb[0].hz);
    p->active.SizeOfEdid=256;
    e[128]=2;e[129]=3;e[130]=4;
    memcpy(e+132,timing,18);e[133]=0x30;
    checksum(e+128);gpu_firmware();
    assert(!gpu_fb[0].hz&&gpu_fb[0].name[0]=='T');
    e[255]^=1;gpu_firmware();
    assert(!gpu_fb[0].hz&&!gpu_fb[0].name[0]);
    e[126]=0;e[77]=1;p->active.SizeOfEdid=128;checksum(e);
    gpu_firmware();assert(gpu_fb[0].hz==60&&!gpu_fb[0].name[0]);
    puts("PASS EDID length, checksum, text sanitization, sync and timing ambiguity");

    p->mode.SizeOfInfo--;
    assert(!screen_open(640,360));
    p->mode.SizeOfInfo++;p->mode.Mode=1;
    assert(!screen_open(640,360));
    p->mode.Mode=0;p->info.PixelsPerScanLine=1919;
    assert(!screen_open(640,360));
    p->info.PixelsPerScanLine=1920;p->mode.FrameBufferSize=1920*1080*4-1;
    assert(!screen_open(640,360));
    puts("PASS inactive, truncated and malformed graphics modes rejected");
}
