#include "windows.h"
#include <emmintrin.h>
#include "metrics.h"

#define W 1280u
#define H 720u
#define TILES 57600u
#define VIEWS 312u
typedef struct {UINT16 slot; UINT8 px[16];} Tile;
_Static_assert(sizeof(Tile)==18,"motion format");
typedef struct {const Tile *start;UINT32 length;} View;
static View views[VIEWS];
static UINT8 *data;
static UINT32 palette[256];
static UINT32 *dest[TILES];

static UINT64 counter(void){
    UINT32 l,r;
    __asm__ volatile("rdtsc":"=a"(l),"=d"(r));
    return ((UINT64)r<<32)|l;
}
static int init_screen(void){
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop=NULL;
    if(EFI_ERROR(BS->HandleProtocol(ST->ConsoleOutHandle,&GraphicsOutputProtocol,(VOID**)&gop))&&
       EFI_ERROR(BS->LocateProtocol(&GraphicsOutputProtocol,NULL,(VOID**)&gop)))return 0;
    if(!gop||!gop->Mode||!gop->Mode->Info||!gop->Mode->FrameBufferBase)return 0;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *m=gop->Mode->Info;
    UINTN pitch=m->PixelsPerScanLine;
    perf.w=m->HorizontalResolution;perf.h=m->VerticalResolution;
    if(perf.w<W||perf.h<H||pitch<perf.w||pitch%16||
       (gop->Mode->FrameBufferBase&63)||gop->Mode->FrameBufferSize/4/pitch<perf.h||
       m->PixelFormat!=PixelBlueGreenRedReserved8BitPerColor)return 0;
    UINT32 *fb=(UINT32 *)(UINTN)gop->Mode->FrameBufferBase;
    UINT32 *origin=fb+((perf.h-H)/2)*pitch+(((perf.w-W)/2)&~15u);
    for(UINTN i=0;i<TILES;i++)dest[i]=origin+(i/80)*pitch+(i%80)*16;
    perf.video=2;
    return 1;
}
static int load_motion(void){
    EFI_LOADED_IMAGE *li=NULL;
    if(EFI_ERROR(BS->HandleProtocol(self,&LoadedImageProtocol,(VOID**)&li)))return 0;
    EFI_FILE_HANDLE root=LibOpenRoot(li->DeviceHandle),f=NULL;
    if(!root)return 0;
    EFI_STATUS rc=root->Open(root,&f,L"\\EFI\\OptiPlexLab\\Motion.bin",EFI_FILE_MODE_READ,0);
    root->Close(root);
    if(EFI_ERROR(rc))return 0;
    EFI_FILE_INFO *info=LibFileInfo(f);
    UINT64 bytes=info?info->FileSize:0;
    if(info)FreePool(info);
    if(bytes<1032 || bytes>64u*1024*1024){f->Close(f);return 0;}
    data=AllocatePool(bytes);
    if(!data){f->Close(f);return 0;}
    UINTN got=bytes;
    rc=f->Read(f,&got,data);
    f->Close(f);
    if(EFI_ERROR(rc)||got!=bytes||CompareMem(data,"DLMOTION",8))return 0;
    CopyMem(palette,data+8,sizeof(palette));
    for(int i=0;i<256;i++)palette[i]&=0xffffff;
    UINTN pos=1032;
    for(UINTN k=0;k<VIEWS;k++){
        if(got-pos<4)return 0;
        UINT32 n;CopyMem(&n,data+pos,4);pos+=4;
        if(n>TILES||n>(got-pos)/sizeof(Tile))return 0;
        const Tile *p=(const Tile *)(data+pos);
        for(UINT32 i=0;i<n;i++)if(p[i].slot>=TILES)return 0;
        views[k]=(View){p,n};pos+=sizeof(Tile)*n;
    }
    return got==pos;
}
static inline __m128i four(const UINT8 *v){
    return _mm_set_epi32(palette[v[3]],palette[v[2]],palette[v[1]],palette[v[0]]);
}
static void present(UINTN idx){
    const Tile *src=views[idx].start;
    for(UINT32 i=0;i<views[idx].length;i++){
        __m128i *v=(__m128i *)dest[src[i].slot];
        const UINT8 *p=src[i].px;
        __m128i a=four(p),b=four(p+4),c=four(p+8),d=four(p+12);
        _mm_stream_si128(v,a);_mm_stream_si128(v+1,b);
        _mm_stream_si128(v+2,c);_mm_stream_si128(v+3,d);
    }
    _mm_sfence();
}
static void pace(UINT64 target,UINT64 rate){
    UINT64 now=counter();
    if(now>=target)return;
    UINT64 us=(target-now)*1000000/rate;
    if(us>1300)BS->Stall(us-900);
    while(counter()<target)__asm__ volatile("pause");
}
static int play(void){
    UINT64 t0=counter();
    if(EFI_ERROR(BS->Stall(50000)))return 1;
    UINT64 rate=(counter()-t0)*20;
    if(rate<1000000||rate>20000000000ULL)return 1;
    __m128i base=_mm_set1_epi32(palette[0]);
    for(UINTN i=0;i<TILES;i++){
        __m128i *v=(__m128i *)dest[i];
        for(int j=0;j<4;j++)_mm_stream_si128(v+j,base);
    }
    _mm_sfence();
    UINT64 epoch=counter(),total=0,peak=0;
    int paused=0,cursor=0,step=0;
    UINTN i=0;
    for(;;){
        EFI_INPUT_KEY key;
        if(ST->ConIn->ReadKeyStroke(ST->ConIn,&key)==EFI_SUCCESS){
            if(key.ScanCode==SCAN_ESC)return -1;
            if(key.UnicodeChar==13)return cursor;
            if(!paused){paused=1;present(300);}
            if(key.ScanCode==SCAN_UP||key.ScanCode==SCAN_DOWN)cursor=1-cursor;
        }
        if(paused){
            if(step!=cursor*11){
                UINT64 start=counter();step+=cursor?1:-1;
                present(300+step);
                pace(start+rate/60,rate);
            }else{
                UINTN event;
                BS->WaitForEvent(1,&ST->ConIn->WaitForKey,&event);
            }
            continue;
        }
        UINT64 start=counter();
        present(i);
        UINT64 dt=counter()-start;
        total+=dt;if(dt>peak)peak=dt;
        if(dt>rate/60)perf.late++;
        perf.frames++;
        perf.magic=LAB_FPS_MAGIC;
        perf.fps10=(UINT32)((perf.frames-1)*rate*10/(start-epoch+1));
        perf.copy100=total*100000/(rate*perf.frames);
        perf.worst100=peak*100000/rate;
        if(++i==300)return 0;
        pace(epoch+rate*i/60,rate);
    }
}
static int choose(void){
    int choice=1;
    BS->SetWatchdogTimer(0,0,0,NULL);
    ST->ConOut->EnableCursor(ST->ConOut,FALSE);
    ST->ConOut->ClearScreen(ST->ConOut);
    if(init_screen()&&load_motion())choice=play();
    else {
        Print(L"OptiPlex Lab: check motion file or display mode. Starting Windows.\r\n");
        BS->Stall(1800000);
    }
    if(data)FreePool(data);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    ST->ConOut->ClearScreen(ST->ConOut);
    ST->ConOut->EnableCursor(ST->ConOut,TRUE);
    return choice;
}
static EFI_STATUS native(void){
    EFI_LOADED_IMAGE *li=NULL;
    EFI_HANDLE child=NULL;
    EFI_STATUS s=BS->HandleProtocol(self,&LoadedImageProtocol,(VOID**)&li);
    if(EFI_ERROR(s)) return s;
    EFI_DEVICE_PATH *dp=FileDevicePath(li->DeviceHandle,L"\\EFI\\OptiPlexLab\\Native.efi");
    if(!dp)return EFI_OUT_OF_RESOURCES;
    s=BS->LoadImage(FALSE,self,dp,NULL,0,&child);
    FreePool(dp);
    if(!EFI_ERROR(s)){
        EFI_LOADED_IMAGE *info=NULL;
        if(!EFI_ERROR(BS->HandleProtocol(child,&LoadedImageProtocol,(VOID**)&info))&&info){
            info->LoadOptions=&perf;
            info->LoadOptionsSize=sizeof(perf);
        }
        s=BS->StartImage(child,NULL,NULL);
    }
    else if(child)BS->UnloadImage(child);
    return s;
}
EFI_STATUS efi_main(EFI_HANDLE image,EFI_SYSTEM_TABLE *sys){
    InitializeLib(image,sys);
    self=image;out=ST->ConOut;
    Print(L"OptiPlex Lab 08\r\n");
    int choice=choose();
    if(choice<0)return EFI_SUCCESS;
    if(!choice){
        EFI_STATUS s=native();
        Print(L"\r\n  Bare Metal unavailable (%r). Starting Windows.\r\n",s);
        BS->Stall(2500000);
    }
    windows();
    return EFI_SUCCESS;
}
