// Snapshot only active linear modes. Never keep firmware handles, EDID
// pointers or GOP callbacks after the boot services handoff.
typedef struct {Display mode;uint64_t bytes;char name[32];unsigned hz;} GpuSurface;
static GpuSurface gpu_fb[8];
static unsigned gpu_count;

// E-EDID detailed timing, 10 kHz pixel clock. GOP has no timing field.
// This is a monitor-advertised rate for the resolution, never a measurement.
static unsigned edid_timing(const uint8_t *t,const Display *s){
    unsigned clock=t[0]+256u*t[1];
    unsigned x=t[2]+((t[4]&0xf0)<<4),y=t[5]+((t[7]&0xf0)<<4);
    if(!clock||x!=s->width||y!=s->height||(t[17]&0xe0))return 0;
    unsigned xb=t[3]+((t[4]&15)<<8),yb=t[6]+((t[7]&15)<<8);
    unsigned xf=t[8]+((t[11]&0xc0)<<2),xs=t[9]+((t[11]&0x30)<<4);
    unsigned yf=(t[10]>>4)+((t[11]&12)<<2),ys=(t[10]&15)+((t[11]&3)<<4);
    if(!xs||!ys||xf+xs>xb||yf+ys>yb)return 0;
    unsigned period=(x+xb)*(y+yb);
    unsigned rate=(clock*10000+period/2)/period;
    return rate>=20&&rate<=1000?rate:0;
}

static void gpu_edid(GpuSurface *s,const EFI_EDID_ACTIVE_PROTOCOL *active){
    if(!active||!active->Edid||active->SizeOfEdid<128)return;
    const uint8_t *e=active->Edid;
    if(e[0]||e[7]||e[18]!=1||e[19]>4||active->SizeOfEdid!=128u*(e[126]+1))return;
    for(unsigned j=1;j<7;j++)if(e[j]!=255)return;
    for(unsigned i=0;i<active->SizeOfEdid;i+=128){
        unsigned sum=0;
        for(unsigned j=0;j<128;j++)sum+=e[i+j];
        if(sum&255)return;
    }
    // Only matching progressive timings are useful. A conflicting DTD
    // means the current refresh cannot be identified from this EDID.
    unsigned rate=0,conflict=0;
    const uint8_t *name=NULL;
    for(unsigned i=0;i<active->SizeOfEdid;i+=128){
        unsigned pos=i?e[i+2]:54;
        if(i&&(e[i]!=2||pos<4))continue; // CTA detailed timings only
        for(;pos+18<=127;pos+=18){
            const uint8_t *t=e+i+pos;
            if(!i&&!t[0]&&!t[1]&&!t[2]&&t[3]==0xfc&&!t[4])name=t+5;
            unsigned hz=edid_timing(t,&s->mode);
            if(!hz)continue;
            if(rate&&rate!=hz)conflict=1;
            rate=hz;
        }
    }
    if(!rate)return;
    s->hz=conflict?0:rate;
    if(!name)return;
    unsigned n=0;
    while(n<13&&name[n]!=10){
        if(name[n]<32||name[n]>126)return;
        n++;
    }
    while(n&&name[n-1]==' ')n--;
    for(unsigned j=0;j<n;j++)s->name[j]=(char)name[j];
    s->name[n]=0;
}

static void gpu_firmware(void){
    gpu_count=0;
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
        gpu_edid(&candidate,active);
        if(!candidate.hz&&!candidate.name[0])continue;
        // Two monitor descriptors on one scanout can indicate a clone.
        // Neither is a unique identity for the surface.
        if(identified&(1u<<index)){s->hz=0;s->name[0]=0;}
        else{*s=candidate;identified|=1u<<index;}
    }
    FreePool(all);
}
