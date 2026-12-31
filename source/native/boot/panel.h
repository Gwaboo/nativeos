// All portable boot and setup views share the same logical coordinates.
enum { SETUP_LEFT=148,SETUP_WIDTH=1304,SETUP_TEXT=177,SETUP_END=1442,
       SETUP_FIRST=196,SETUP_STEP=42,SETUP_EM=24 };
static void setup_header(const char *title,unsigned reveal){
    begin_frame();
    emit_op(0,0,screen.width,screen.height,FILL,0,display_color(0x0b1526));
    // Keep the same content width on ultrawide displays.
    int w=screen.width,h=screen.height;
    if(w>2*h){int view=h*16/9;viewport=(Damage){(w-view)/2,0,view,h};}
    begin_layer();
    int height=40-(int)((20-reveal)*(20-reveal)*36/400);
    box(SETUP_LEFT,114-height,7,height,0xff9754);
    begin_layer();
    label(179,107,420,39,0xf6f9ff,"NativeOS");
    label(435,105,1480,32,0xc7d5ea,title);
    box(SETUP_LEFT,148,SETUP_WIDTH,2,0x2b405b);
}
static void setup_highlight(int y){
    box(SETUP_LEFT,y-30,SETUP_WIDTH,37,0x162841);
    box(SETUP_LEFT,y-30,4,37,0xff9754);
}
static void setup_line(int y,const char *s,unsigned color){
    label(SETUP_TEXT,y,SETUP_END,SETUP_EM,color,s);
}
static int setup_secure;
static CHAR16 setup_read(void){
    EFI_INPUT_KEY key;
    if(EFI_ERROR(ST->ConIn->ReadKeyStroke(ST->ConIn,&key))||key.ScanCode==SCAN_ESC)return 27;
    if(key.ScanCode==SCAN_UP||key.ScanCode==SCAN_DOWN)return (CHAR16)(0x100+key.ScanCode);
    CHAR16 c=key.UnicodeChar;
    if(c>='a'&&c<='z')c-=32;
    return c?c:27;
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
