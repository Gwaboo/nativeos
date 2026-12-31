// Firmware chooser. Disk discovery and boot actions stay in the callers.
#include "gop.h"
#include "panel.h"
#include "version.h"
static int setup_flag(CHAR16 *name){
    EFI_GUID global=EFI_GLOBAL_VARIABLE;
    UINT8 v=0;
    UINTN n=1;
    EFI_STATUS s=RT->GetVariable(name,&global,NULL,&n,&v);
    return s==EFI_SUCCESS&&n==1&&v<=1?v:-1;
}
static int setup_secure;
static void setup_init(void){
    BS->SetWatchdogTimer(0,0,0,NULL);
    setup_secure=setup_flag(L"SecureBoot");
    if(setup_secure==1&&setup_flag(L"SetupMode")!=0)setup_secure=-1;
}
static CHAR16 setup_read(void){
    EFI_INPUT_KEY key;
    if(EFI_ERROR(ST->ConIn->ReadKeyStroke(ST->ConIn,&key))||key.ScanCode==SCAN_ESC)return 27;
    if(key.ScanCode==SCAN_UP||key.ScanCode==SCAN_DOWN)return (CHAR16)(0x100+key.ScanCode);
    CHAR16 c=key.UnicodeChar;
    if(c>='a'&&c<='z')c-=32;
    return c;
}
static inline void setup_ack(void){
    if(!EFI_ERROR(WaitForSingleEvent(ST->ConIn->WaitForKey,0)))setup_read();
}
static void setup_title(CHAR16 *heading){
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    ST->ConOut->ClearScreen(ST->ConOut);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTCYAN);
    Print(L"\r\n   NativeOS  " NATIVE_VERSION_W L"       /       %s\r\n\r\n",heading);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    Print(L"   Secure Boot   %s\r\n\r\n",setup_secure==1?L"On":setup_secure==0?L"Off":L"Unknown");
}
// Use the desktop's font, scene composer and display writer, with the
// firmware text console as a fallback for serial output and non-GOP PCs.
enum { BOOT_FPS=50 };
typedef struct {char key;const char *title,*detail;} SetupAction;
typedef struct {
    const char *title;
    CHAR16 *heading;
    const SetupAction *rows;
    unsigned count;
} SetupMenu;
static char setup_shortcut(const SetupAction *action){
    return action->key+('a'-'A');
}
static const SetupAction media_actions[]={
    {'L',"Run Live","Direct hardware"},
    {'D',"Debug","Linux-hosted virtual machine"},
    {'I',"Install","Install, update or roll back NativeOS"},
    {'X',"Exit","Return to firmware"}
};
static const SetupAction install_actions[]={
    {'D',"Install to a drive","Use free space or shrink FAT32, NTFS or ext4"},
    {'I',"Prepared partition","Use an empty NATIVEOS volume"},
    {'P',"Partitions","Resize or delete a partition"},
    {'E',"UEFI boot menu","Register an installed copy of NativeOS"},
    {'A',"Update NativeOS","Apply a signed system release"},
    {'R',"Roll back","Return to the previous release"},
    {'B',"Back","Return to the start menu"}
};
static const SetupMenu media_menu={"Start   /   Installation media",L"UEFI x86-64",
    media_actions,sizeof media_actions/sizeof *media_actions};
static const SetupMenu install_menu={"Install   /   Maintenance",L"Install and maintenance",
    install_actions,sizeof install_actions/sizeof *install_actions};

// Only dispatch visible actions. Numeric shortcuts belong to the installed menu.
static CHAR16 setup_pick(const SetupMenu *menu,unsigned choice,CHAR16 key){
    if(key==27)return 27;
    if(key=='\r')return menu->rows[choice].key;
    if(menu==&media_menu&&key=='U')return key;
    if(key=='1')key='N';
    if(key=='2')key='W';
    for(unsigned i=0;i<menu->count;i++)if(key==menu->rows[i].key)return key;
    return 0;
}
static void setup_paint(const SetupMenu *menu,unsigned frame,unsigned total,unsigned choice){
    unsigned remaining=frame<total*BOOT_FPS?total*BOOT_FPS-frame:0;
    unsigned seconds=(remaining+BOOT_FPS-1)/BOOT_FPS;
    setup_header(menu->title,!total||frame>=20?20:frame);
    setup_line(SETUP_FIRST,"Version " NATIVE_VERSION "     /     x86-64 UEFI",0xc7d5ea);
    label(1120,SETUP_FIRST,SETUP_END,SETUP_EM,0xc7d5ea,
          setup_secure==1?"Secure Boot   On":setup_secure==0?"Secure Boot   Off":"Secure Boot   Unknown");
    int y=SETUP_FIRST+58;
    for(unsigned i=0;i<menu->count;i++,y+=SETUP_STEP){
        const SetupAction *entry=menu->rows+i;
        char key[]="[ ]";key[1]=setup_shortcut(entry);
        begin_layer();
        if(i==choice)setup_highlight(y);
        unsigned ink=i==choice?0xf7f9ff:0xc7d5ea;
        setup_line(y,key,ink);
        label(229,y,575,SETUP_EM,ink,entry->title);
        label(600,y,SETUP_END,SETUP_EM,ink,entry->detail);
    }
    begin_layer();
    setup_line(y+18,menu==&install_menu?"up / down    Select           enter    Open            esc    Back":"up / down    Select           enter    Start           esc    Firmware",0xc7d5ea);
    if(menu==&media_menu)label(850,y+18,1200,SETUP_EM,0xc7d5ea,"u    Refresh catalogue");
    if(total){
        begin_layer();
        char text[]="Starting in 0 s";
        text[12]=(char)('0'+seconds);
        label(1220,y+18,SETUP_END,SETUP_EM,0xf7f9ff,text);
        begin_layer();
        box(SETUP_LEFT,y+50,SETUP_WIDTH,3,0x283c54);
        box(SETUP_LEFT,y+50,SETUP_WIDTH*remaining/(total*BOOT_FPS),3,0xff9754);
    }
    setup_present();
}
static int setup_timer(EFI_EVENT *event,EFI_TIMER_DELAY mode,UINT64 ticks){
    if(EFI_ERROR(BS->CreateEvent(EVT_TIMER,0,NULL,NULL,event)))return 0;
    if(!EFI_ERROR(BS->SetTimer(*event,mode,ticks)))return 1;
    BS->CloseEvent(*event);
    return 0;
}
static CHAR16 setup_choice(const SetupMenu *menu,unsigned total){
    setup_title(menu->heading);
    for(unsigned i=0;i<menu->count;i++){
        const SetupAction *action=menu->rows+i;
        Print(L"   [%c]  %a   %a\r\n",setup_shortcut(action),action->title,action->detail);
    }
    if(menu==&install_menu)Print(L"   esc  Back\r\n");
    else Print(L"   enter  Start selected    esc  Firmware%s\r\n\r\n",
               menu==&media_menu?L"    u  Refresh catalogue":L"");
    if(total)Print(menu==&media_menu?L"   Live starts in %d seconds. Internal disks stay untouched.\r\n":
                        L"   NativeOS starts in %d seconds.\r\n",total);
    void *mem=screen_open()?AllocatePool(canvas_bytes()):NULL;
    if(mem){
        canvas_init(mem);
        ST->ConOut->EnableCursor(ST->ConOut,FALSE);
    }
    // The deadline wins over queued frames. If animation is unavailable,
    // the same event wait still handles the deadline and keyboard.
    EFI_EVENT events[3]={ST->ConIn->WaitForKey};
    UINTN n=1;
    if(total&&setup_timer(&events[1],TimerRelative,total*10000000ULL)){
        n=2;
        if(mem&&setup_timer(&events[2],TimerPeriodic,10000000/BOOT_FPS))n=3;
    }else total=0;
    unsigned frame=0,choice=0;
    CHAR16 key=27;
    for(;;){
        if(mem)setup_paint(menu,frame,total,choice);
        UINTN ready;
        if(EFI_ERROR(BS->WaitForEvent(n,events,&ready))){key=27;break;}
        if(ready==1){key=menu->rows[0].key;break;}
        if(ready==2){frame++;continue;}
        CHAR16 input=setup_read();
        key=setup_pick(menu,choice,input);
        if(key)break;
        while(n>1)BS->CloseEvent(events[--n]);
        total=0;
        if(mem&&input==0x100+SCAN_UP)choice=choice?choice-1:menu->count-1;
        if(mem&&input==0x100+SCAN_DOWN)choice=(choice+1)%menu->count;
    }
    while(n>1)BS->CloseEvent(events[--n]);
    // Paint the handoff before releasing the menu canvas. Firmware text
    // would otherwise overwrite the middle of the selection.
    int debug=menu==&media_menu&&key=='D';
    if(debug||(menu==&install_menu&&key!='B'&&key!=27)){
        if(mem){
            setup_header(debug?"Debug":menu->title,20);
            setup_line(SETUP_FIRST,"Starting the temporary Linux environment...",0xc7d5ea);
            setup_present();
        }else Print(L"   Loading NativeOS %s...\r\n",debug?L"Debug":L"Install");
    }
    if(mem){
        surface=NULL;recording=NULL;
        FreePool(mem);
        ST->ConOut->EnableCursor(ST->ConOut,TRUE);
    }
    return key;
}

static SetupMenu installed_menu(SetupAction rows[3],int windows,int online){
    unsigned n=0;
    rows[n++]=(SetupAction){'N',"NativeOS","Start the installed desktop"};
    if(windows)rows[n++]=(SetupAction){'W',"Windows","Windows Boot Manager"};
    if(online)rows[n++]=(SetupAction){'U',"NativeOS online","Refresh the app catalogue"};
    return (SetupMenu){"Start   /   Installed system",L"Start",rows,n};
}
