// Use the desktop's font, scene composer and display writer, with the
// firmware text console as a fallback for serial output and non-GOP PCs.
enum { BOOT_FPS=50 };
typedef struct {char key;const char *title,*detail;} SetupAction;
static const SetupAction media_actions[]={
    {'L',"Try NativeOS","Live desktop in RAM"},
    {'D',"Install to a drive","Choose a drive and partition space"},
    {'I',"Prepared partition","Use an empty NATIVEOS volume"},
    {'A',"Update NativeOS","Apply a signed system release"},
    {'R',"Roll back","Return to the previous release"},
    {'U',"Live online","Refresh the app catalogue"}
};
static const SetupAction installed_actions[]={
    {'N',"NativeOS","Start the installed desktop"},
    {'W',"Windows","Windows Boot Manager"},
    {'U',"NativeOS online","Refresh the app catalogue"}
};
static const SetupAction *setup_action(int live,int windows,unsigned index){
    return live?media_actions+index:installed_actions+index+(!windows&&index);
}
static void setup_paint(int live,int windows,unsigned frame,unsigned total,unsigned choice,unsigned count){
    unsigned remaining=frame<total*BOOT_FPS?total*BOOT_FPS-frame:0;
    unsigned seconds=(remaining+BOOT_FPS-1)/BOOT_FPS;
    setup_header(live?"Start   /   Installation media":"Start   /   Installed system",
                 !total||frame>=20?20:frame);
    setup_line(SETUP_FIRST,"Version " NATIVE_VERSION "     /     x86-64 UEFI",0xc7d5ea);
    label(1120,SETUP_FIRST,SETUP_END,SETUP_EM,0xc7d5ea,
          setup_secure==1?"Secure Boot   On":setup_secure==0?"Secure Boot   Off":"Secure Boot   Unknown");
    int y=SETUP_FIRST+58;
    for(unsigned i=0;i<count;i++,y+=SETUP_STEP){
        const SetupAction *entry=setup_action(live,windows,i);
        char key[]="[ ]";key[1]=entry->key;
        begin_layer();
        if(i==choice)setup_highlight(y);
        unsigned ink=i==choice?0xf7f9ff:0xc7d5ea;
        setup_line(y,key,ink);
        label(229,y,575,SETUP_EM,ink,entry->title);
        label(600,y,SETUP_END,SETUP_EM,ink,entry->detail);
    }
    begin_layer();
    setup_line(y+18,"Up / Down    Select           Enter    Start           Esc    Firmware",0xc7d5ea);
    if(total){
        begin_layer();
        char text[]="Starting in 0 s";
        text[12]=(char)('0'+seconds);
        label(1220,y+18,SETUP_END,SETUP_EM,0xf7f9ff,text);
        begin_layer();
        box(SETUP_LEFT,y+50,SETUP_WIDTH,3,0x283c54);
        box(SETUP_LEFT,y+50,SETUP_WIDTH*remaining/(total*BOOT_FPS),3,0xff9754);
    }
    viewport=(Damage){0};
    present_frame(!surface->valid,raster_span);
}
static CHAR16 setup_choice(int live,int windows,unsigned total){
    void *mem=screen_open(640,360)?AllocatePool(canvas_bytes()):NULL;
    if(mem){
        canvas_init(mem);
        ST->ConOut->EnableCursor(ST->ConOut,FALSE);
    }
    unsigned count=live?sizeof media_actions/sizeof *media_actions:
                        sizeof installed_actions/sizeof *installed_actions-!windows;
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
        if(mem)setup_paint(live,windows,animated?frame:20,total,choice,count);
        if(animated&&total){
            UINTN ready;
            if(EFI_ERROR(BS->WaitForEvent(3,events,&ready))){key=27;break;}
            if(ready==1)break;
            if(ready==2){frame++;continue;}
            key=setup_read();
        }else key=setup_key(total*10000000ULL);
        if(mem&&(key==0x100+SCAN_UP||key==0x100+SCAN_DOWN)){
            if(animated&&total){
                BS->SetTimer(events[1],TimerCancel,0);
                BS->SetTimer(events[2],TimerCancel,0);
            }
            total=0;
            choice=(choice+(key==0x100+SCAN_UP?count-1:1))%count;
            continue;
        }
        if(key=='\r')key=setup_action(live,windows,choice)->key;
        break;
    }
    for(unsigned i=1;i<3;i++)if(events[i])BS->CloseEvent(events[i]);
    if(mem){
        surface=NULL;recording=NULL;
        FreePool(mem);
        ST->ConOut->EnableCursor(ST->ConOut,TRUE);
    }
    return key;
}
static EFI_STATUS installed_choice(void){
    EFI_HANDLE win=setup_windows();
    unsigned delay=2;
    for(;;){
        setup_title(L"Start");
        Print(L"   [Enter] NativeOS    [U] Check catalogue    [Esc] Firmware\r\n");
        if(win)Print(L"   [W]     Windows Boot Manager\r\n");
        if(delay)Print(L"   NativeOS starts in 2 seconds.\r\n");
        form.title[0]=0;
        CHAR16 key=setup_choice(0,win!=NULL,delay);
        if(!key||key=='\r'||key=='N'||key=='1')return EFI_SUCCESS;
        if(key=='U'){net_collect();return EFI_SUCCESS;}
        if(key==27)return EFI_ABORTED;
        if(win&&(key=='W'||key=='2')){
            EFI_STATUS r=setup_start_windows(win);
            setup_title(L"Windows Boot Manager");
            Print(L"   Returned to NativeOS (%r). Press any key.\r\n",r);
            setup_key(0);
        }
        delay=0;
    }
}
