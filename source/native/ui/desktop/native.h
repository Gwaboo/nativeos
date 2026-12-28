#include "desktop.h"

extern int lab_board(unsigned,unsigned char *,unsigned);
extern unsigned usb_volume_type(unsigned);
static int ui_diagnostic(unsigned code,unsigned char *buf,unsigned cap){return lab_board(code,buf,cap);}
static unsigned long long ui_ms(void){return lab_time();}
static int ui_media(void){return xc.attached+xc.removed+xc.changes;}
static int ui_frequency(unsigned target){
    unsigned values[4]={0};
    if(!lab_frequency(target,values))return 0;
    desk.last_target=values[0];return 1;
}
static unsigned rtc_start;
static int time_known;
static void ui_metrics(void){
    desk.up=lab_time()/1000;
    unsigned minutes=((rtc_start+desk.up)/60)%1440;
    if(time_known){
        char *p=desk.time;
        if(minutes<600)*p++='0';
        p=number(p,minutes/60);*p++=':';
        if(minutes%60<10)*p++='0';
        number(p,minutes%60);
    }else copy_text(desk.time,sizeof desk.time,"--:--");
    desk.rx=frames;desk.tx=sent;desk.acks=acks;
    desk.devices=0;
    for(unsigned i=0;i<X_SLOTS;i++)browser_drives[i]=usb_volume_type(i)!=0;
    for(unsigned i=0;i<xc.used&&desk.devices<8;i++){
        XSlot *s=xc.slots_used+i;
        if(!s->port||s->retiring)continue;
        char *p=number(append_text(desk.usb[desk.devices++],"Port "),s->port);
        if(s->down)p=number(append_text(p,"."),s->down);
        p=append_text(p,"   /   ");
        p=append_text(p,s->cls==8?"Storage":s->cls==9?"Hub":s->cls==3?
           (s->protocol==2?"Mouse":"Keyboard"):"USB device");
        append_text(p,s->ejected?"   Safe to remove":s->ready?"   Ready":"   Present");
    }
    if(shown(APP_SETTINGS)&&desk.section==4)ui_frequency(0);
}
static int desktop_report(unsigned request,unsigned char *dst,unsigned cap){
    if(request)desk.requested=request;
    char line[260];
    char *p=append_text(line,"Desktop | ");
    int id=foreground();
    p=append_text(p,id<0?"Home":names[id]);
    if(id==APP_SETTINGS)p=append_text(append_text(p," / "),sections[desk.section]);
    p=append_text(p,desk.solid?" | Solid":" | Alpine");
    p=number(append_text(p," | events "),desk.events);
    p=number(append_text(p," | dropped "),desk.drops);
    p=number(append_text(p," | render errors "),desk.errors);
    p=number(append_text(p," | commands "),surface->frames[surface->front].used);
    if(id==APP_FILES)p=number(append_text(p," | entries "),browser.count);
    if(request)p=append_text(p," | view queued");
    p=append_text(p,"\r\n");
    unsigned n=(unsigned)(p-line);if(n>cap)n=cap;
    for(unsigned i=0;i<n;i++)dst[i]=line[i];
    return (int)n;
}

// Load the prepared image before handoff. At 1080p the file goes straight
// to its final allocation. Other modes resample once and free the source.
static unsigned desktop_wallpaper(EFI_LOADED_IMAGE *loaded){
    EFI_TIME t={0};
    if(RT&&RT->GetTime&&!EFI_ERROR(RT->GetTime(&t,NULL))){
        time_known=1;rtc_start=t.Hour*3600u+t.Minute*60u+t.Second;
    }
    enum { PIXELS=1920*1080, BYTES=PIXELS*4 };
    UINTN size=0;
    EFI_PHYSICAL_ADDRESS mem=0;
    UINTN count=((UINTN)screen.width*screen.height*4+4095)/4096;
    if(EFI_ERROR(BS->AllocatePages(AllocateAnyPages,EfiLoaderData,count,&mem)))return 0;
    UINT32 *dst=(void *)(UINTN)mem,*src=dst;
    if(screen.width!=1920||screen.height!=1080)src=AllocatePool(BYTES);
    int ok=src&&read_local(loaded,L"\\EFI\\OptiPlexLab\\Alpine.bgrx",(UINT8*)src,BYTES,&size)&&size==BYTES;
    if(ok){
        if(src!=dst||screen.red_first){
            for(unsigned y=0;y<screen.height;y++)for(unsigned x=0;x<screen.width;x++)
                dst[y*screen.width+x]=display_color(src[(y*1080/screen.height)*1920+x*1920/screen.width]&0xffffff);
        }
        canvas_background(dst);
    }
    if(src&&src!=dst)FreePool(src);
    if(!ok){BS->FreePages(mem,count);return 0;}
    return (unsigned)count;
}
