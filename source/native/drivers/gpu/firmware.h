// Snapshot only active linear modes. Never keep firmware handles, EDID
// pointers or GOP callbacks after the boot services handoff.
#include "edid.h"
typedef struct {Display mode;uint64_t bytes;char name[32];unsigned hz;} GpuSurface;
static GpuSurface gpu_fb[8];
static GpuTimings gpu_timings[8];
static unsigned gpu_count;

static void gpu_firmware(void){
    gpu_count=0;
    for(unsigned j=0;j<8;j++)gpu_timings[j].count=0;
    if(!screen_aperture_size)return;
    gpu_fb[gpu_count++]=(GpuSurface){.mode=screen,.bytes=screen_aperture_size};
    EFI_GUID edid=EFI_EDID_ACTIVE_PROTOCOL_GUID;
    EFI_HANDLE *all=NULL;UINTN n=0;
    if(EFI_ERROR(BS->LocateHandleBuffer(ByProtocol,&GraphicsOutputProtocol,NULL,&n,&all))||!all)return;
    unsigned identified=0;
    for(UINTN i=0;i<n;i++){
        EFI_GRAPHICS_OUTPUT_PROTOCOL *g=NULL;
        GpuSurface candidate={0};
        if(EFI_ERROR(BS->HandleProtocol(all[i],&GraphicsOutputProtocol,(VOID **)&g))||
           !gop_surface(g,640,360,&candidate.mode))continue;
        uint64_t a=(uintptr_t)candidate.mode.pixels;
        candidate.bytes=g->Mode->FrameBufferSize;
        unsigned index=0;
        for(;index<gpu_count;index++){
            uint64_t b=(uintptr_t)gpu_fb[index].mode.pixels;
            if(a<b+gpu_fb[index].bytes&&b<a+candidate.bytes)break;
        }
        if(index==gpu_count){
            if(gpu_count==sizeof gpu_fb/sizeof gpu_fb[0])continue;
            gpu_fb[gpu_count++]=candidate;
        }
        // An exact alias (often ConsoleOut) may supply the physical
        // monitor's EDID. A partial overlap is never a second scanout.
        GpuSurface *s=gpu_fb+index;
        if(s->mode.pixels!=candidate.mode.pixels||s->bytes!=candidate.bytes||
           s->mode.width!=candidate.mode.width||s->mode.height!=candidate.mode.height||
           s->mode.pitch!=candidate.mode.pitch||s->mode.red_first!=candidate.mode.red_first)continue;
        EFI_EDID_ACTIVE_PROTOCOL *active=NULL;
        if(EFI_ERROR(BS->HandleProtocol(all[i],&edid,(VOID **)&active)))continue;
        if(!active||!active->Edid||!active->SizeOfEdid)continue;
        // Even a second malformed descriptor means this might be a clone.
        // Do not apply a single sink's timing to multiple physical outputs.
        if(identified&(1u<<index)){
            s->hz=0;s->name[0]=0;gpu_timings[index].count=0;
            continue;
        }
        identified|=1u<<index;
        edid_parse(gpu_timings+index,active->Edid,active->SizeOfEdid,
                   s->mode.width,s->mode.height,s->name,&s->hz);
    }
    FreePool(all);
}
