// Boot-time adapter for the firmware's current graphics mode.
#ifndef LAB_GOP_H
#define LAB_GOP_H
#include "frame.h"
static uint64_t screen_aperture_size;
static int gop_surface(EFI_GRAPHICS_OUTPUT_PROTOCOL *g,Display *out){
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *mode=g?g->Mode:NULL;
    if(!mode||mode->Mode>=mode->MaxMode||!mode->Info||mode->SizeOfInfo<sizeof(*mode->Info)||
       !mode->FrameBufferBase||(mode->FrameBufferBase&3)||
       mode->FrameBufferSize>UINTPTR_MAX-mode->FrameBufferBase)return 0;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *m=mode->Info;
    Display s={(UINT32 *)(UINTN)mode->FrameBufferBase,m->HorizontalResolution,
        m->VerticalResolution,m->PixelsPerScanLine,
        m->PixelFormat==PixelRedGreenBlueReserved8BitPerColor};
    if((unsigned)m->PixelFormat>PixelBlueGreenRedReserved8BitPerColor||
       !display_geometry(s.width,s.height,s.pitch,mode->FrameBufferSize))return 0;
    *out=s;
    return 1;
}
static int screen_open(void){
    EFI_GRAPHICS_OUTPUT_PROTOCOL *g=NULL;
    if(EFI_ERROR(BS->HandleProtocol(ST->ConsoleOutHandle,&GraphicsOutputProtocol,(VOID**)&g))&&
       EFI_ERROR(BS->LocateProtocol(&GraphicsOutputProtocol,NULL,(VOID**)&g)))return 0;
    if(!gop_surface(g,&screen))return 0;
    screen_aperture_size=g->Mode->FrameBufferSize;
    return 1;
}
#endif
