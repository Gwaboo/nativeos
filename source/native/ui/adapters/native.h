#include "../desktop/desktop.h"
#include "hardware.h"

static const char *ui_power(int off){
    if(!off&&!lab_can_reboot())return "Restart is unavailable on this platform.";
    if(off&&(!RT||!RT->ResetSystem))return "Shutdown is unavailable on this platform.";
    for(unsigned i=0;i<X_MOUNTS;i++)if(usb_disk[i]&&!usb_eject(i))
        return "USB storage could not be flushed. Power action cancelled.";
    power_action(off);
    return "Power action failed. Power cycle the computer.";
}

extern int lab_board(unsigned,unsigned char *,unsigned);
static int ui_diagnostic(unsigned code,unsigned char *buf,unsigned cap){return lab_board(code,buf,cap);}
static unsigned long long ui_ms(void){return lab_time();}
// Show only the keys held right now, locally, during the F11 check.
static int ui_keys(char *out){
    static const char *const mods[]={"L Ctrl","L Shift","L Alt","L Win","R Ctrl","R Shift","R Alt","R Win"};
    static const char *const special[]={"Enter","Esc","Backspace","Tab","Space","-","=","[","]","\\","#",";","'","\x60",",",".","/","Caps Lock",
        "F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12","PrtSc","Scroll Lock","Pause",
        "Insert","Home","PgUp","Delete","End","PgDn","Right","Left","Down","Up","Num Lock",
        "Num /","Num *","Num -","Num +","Num Enter","Num 1","Num 2","Num 3","Num 4","Num 5","Num 6","Num 7",
        "Num 8","Num 9","Num 0","Num .","ISO","Menu","Power","Num ="};
    char buf[180]={0},*p=buf;
    for(unsigned k=0;k<xhost_count;k++)for(unsigned i=0;i<xhosts[k].used;i++){
        XSlot *s=xhosts[k].slots_used[i];
        if(!s)continue;
        if(!s->ready||s->retiring||s->cls!=USB_HID||!(s->protocol&1))continue;
        BootKeyboard *kb=&s->keyboard;
        for(unsigned j=0;j<8&&p<buf+160;j++)if(kb->mods&(1u<<j))
            p=append_text(append_text(p,mods[j]),"   ");
        for(unsigned j=0;j<6&&p<buf+160;j++){
            unsigned k=kb->held[j];
            if(k<4)continue;
            if(k<40)*p++="ABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890"[k-4];
            else if(k<104)p=append_text(p,special[k-40]);
            else p=number(append_text(p,"HID "),k);
            p=append_text(p,"   ");
        }
    }
    if(same_text(out,buf))return 0;
    copy_text(out,sizeof buf,buf);return 1;
}
static int ui_media(void){
    unsigned revision=0;
    for(unsigned i=0;i<xhost_count;i++)revision+=xhosts[i].attached+xhosts[i].probed+xhosts[i].removed+xhosts[i].changes;
    return revision;
}
static int ui_frequency(unsigned target){
    unsigned values[4]={0};
    if(!lab_frequency(target,values))return 0;
    desk.last_target=values[0];return 1;
}
static unsigned rtc_start;
static int time_known;
static const char *ui_wifi_status(void){return wifi.status;}
static void ui_metrics(void){
    mouse_rates(ticks());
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
    if(shown(APP_SETTINGS)&&desk.section==SEC_CPU)ui_frequency(0);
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
    int ok=src&&read_local(loaded,PLATFORM_WALLPAPER,(UINT8*)src,BYTES,&size)&&size==BYTES;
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
