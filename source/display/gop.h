// Single boot-time adapter for the firmware's current graphics mode.
#ifndef LAB_GOP_H
#define LAB_GOP_H
#include "frame.h"
static int screen_open(unsigned min_width,unsigned min_height){
    EFI_GRAPHICS_OUTPUT_PROTOCOL *g=NULL;
    if(EFI_ERROR(BS->HandleProtocol(ST->ConsoleOutHandle,&GraphicsOutputProtocol,(VOID**)&g))&&
       EFI_ERROR(BS->LocateProtocol(&GraphicsOutputProtocol,NULL,(VOID**)&g)))return 0;
    if(!g||!g->Mode||!g->Mode->Info||!g->Mode->FrameBufferBase)return 0;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *m=g->Mode->Info;
    Display s={(UINT32 *)(UINTN)g->Mode->FrameBufferBase,m->HorizontalResolution,
        m->VerticalResolution,m->PixelsPerScanLine,
        m->PixelFormat==PixelRedGreenBlueReserved8BitPerColor};
    if(s.width<min_width||s.height<min_height||s.pitch<s.width||
       s.width>16384||s.height>16384||
       ((uint64_t)(s.height-1)*s.pitch+s.width)*4>g->Mode->FrameBufferSize||
       m->PixelFormat>PixelBlueGreenRedReserved8BitPerColor||
       g->Mode->FrameBufferSize/4/s.pitch<s.height)return 0;
    screen=s;
    return 1;
}
#endif
