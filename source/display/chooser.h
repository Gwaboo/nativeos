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
    return c?c:' ';
}
static CHAR16 setup_key(UINT64 timeout){
    EFI_STATUS s=WaitForSingleEvent(ST->ConIn->WaitForKey,timeout);
    return s==EFI_TIMEOUT?0:EFI_ERROR(s)?27:setup_read();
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
enum { MENU_INSTALLED,MENU_LIVE,MENU_INSTALL,MENU_LAB };
typedef struct {char key;const char *title,*detail;} SetupAction;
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
static const SetupAction installed_actions[]={
    {'N',"NativeOS","Start the installed desktop"},
    {'W',"Windows","Windows Boot Manager"},
    {'U',"NativeOS online","Refresh the app catalogue"}
};
static const SetupAction *setup_action(int menu,int windows,unsigned index){
    if(menu==MENU_INSTALL)return install_actions+index;
    if(menu==MENU_LIVE)return media_actions+index;
    return installed_actions+index+(!windows&&index);
}
static void setup_paint(int menu,int windows,unsigned frame,unsigned total,unsigned choice,unsigned count){
    unsigned remaining=frame<total*BOOT_FPS?total*BOOT_FPS-frame:0;
    unsigned seconds=(remaining+BOOT_FPS-1)/BOOT_FPS;
    setup_header(menu==MENU_INSTALL?"Install   /   Maintenance":menu==MENU_LIVE?"Start   /   Installation media":"Start   /   Installed system",
                 !total||frame>=20?20:frame);
    setup_line(SETUP_FIRST,"Version " NATIVE_VERSION "     /     x86-64 UEFI",0xc7d5ea);
    label(1120,SETUP_FIRST,SETUP_END,SETUP_EM,0xc7d5ea,
          setup_secure==1?"Secure Boot   On":setup_secure==0?"Secure Boot   Off":"Secure Boot   Unknown");
    int y=SETUP_FIRST+58;
    for(unsigned i=0;i<count;i++,y+=SETUP_STEP){
        const SetupAction *entry=setup_action(menu,windows,i);
        char key[]="[ ]";key[1]=setup_shortcut(entry);
        begin_layer();
        if(i==choice)setup_highlight(y);
        unsigned ink=i==choice?0xf7f9ff:0xc7d5ea;
        setup_line(y,key,ink);
        label(229,y,575,SETUP_EM,ink,entry->title);
        label(600,y,SETUP_END,SETUP_EM,ink,entry->detail);
    }
    begin_layer();
    setup_line(y+18,menu==MENU_INSTALL?"up / down    Select           enter    Open            esc    Back":"up / down    Select           enter    Start           esc    Firmware",0xc7d5ea);
    if(menu==MENU_LIVE)label(850,y+18,1200,SETUP_EM,0xc7d5ea,"u    Refresh catalogue");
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
static CHAR16 setup_choice(int menu,int windows,unsigned total){
    unsigned count=menu==MENU_INSTALL?sizeof install_actions/sizeof *install_actions:
                   menu==MENU_LIVE?sizeof media_actions/sizeof *media_actions:
                   menu==MENU_LAB?2:
                        sizeof installed_actions/sizeof *installed_actions-!windows;
    setup_title(menu==MENU_INSTALL?L"Install and maintenance":menu==MENU_LIVE?L"UEFI x86-64":L"Start");
    for(unsigned i=0;i<count;i++){
        const SetupAction *action=setup_action(menu,windows,i);
        Print(L"   [%c]  %a   %a\r\n",setup_shortcut(action),action->title,action->detail);
    }
    if(menu==MENU_INSTALL)Print(L"   esc  Back\r\n");
    else Print(L"   enter  Start selected    esc  Firmware%s\r\n\r\n",
               menu==MENU_LIVE?L"    u  Refresh catalogue":L"");
    if(total)Print(menu==MENU_LIVE?L"   Live starts in %d seconds. Internal disks stay untouched.\r\n":
                        L"   NativeOS starts in %d seconds.\r\n",total);
    void *mem=screen_open(640,360)?AllocatePool(canvas_bytes()):NULL;
    if(mem){
        canvas_init(mem);
        ST->ConOut->EnableCursor(ST->ConOut,FALSE);
    }
    // The deadline is independent of rendering speed or missed animation
    // ticks. Firmware sleeps between input, the next frame and the deadline.
    EFI_EVENT events[3]={ST->ConIn->WaitForKey,NULL,NULL};
    int animated=mem&&total&&
        BS->CreateEvent(EVT_TIMER,0,NULL,NULL,&events[1])==EFI_SUCCESS&&
        BS->CreateEvent(EVT_TIMER,0,NULL,NULL,&events[2])==EFI_SUCCESS&&
        BS->SetTimer(events[1],TimerRelative,total*10000000ULL)==EFI_SUCCESS&&
        BS->SetTimer(events[2],TimerPeriodic,10000000/BOOT_FPS)==EFI_SUCCESS;
    unsigned frame=0,choice=0;
    CHAR16 key=0;
    for(;;){
        if(mem)setup_paint(menu,windows,frame,total,choice,count);
        if(animated&&total){
            UINTN ready;
            if(EFI_ERROR(BS->WaitForEvent(3,events,&ready))){key=27;break;}
            if(ready==1)break;
            if(ready==2){frame++;continue;}
            key=setup_read();
        }else key=setup_key(total*10000000ULL);
        if(key==' '||(mem&&(key==0x100+SCAN_UP||key==0x100+SCAN_DOWN))){
            if(animated&&total){
                BS->SetTimer(events[1],TimerCancel,0);
                BS->SetTimer(events[2],TimerCancel,0);
            }
            total=0;
            if(key!=' ')choice=(choice+(key==0x100+SCAN_UP?count-1:1))%count;
            continue;
        }
        if(key=='\r')key=setup_action(menu,windows,choice)->key;
        break;
    }
    for(unsigned i=1;i<3;i++)if(events[i])BS->CloseEvent(events[i]);
    // Paint the handoff before releasing the menu canvas. Firmware text
    // would otherwise overwrite the middle of the selection.
    int debug=menu==MENU_LIVE&&key=='D';
    if(debug||(menu==MENU_INSTALL&&key!='B'&&key!=27)){
        if(mem){
            setup_header(debug?"Debug":"Install   /   Maintenance",20);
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
