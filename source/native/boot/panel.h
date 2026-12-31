// Mirror the same messages to the firmware console and the shared renderer.
// Retain only a screenful of ASCII, never a second desktop framebuffer.
#include <stdarg.h>
enum { SETUP_ROWS=22, SETUP_COLS=98 };
typedef struct {
    char title[72],line[SETUP_ROWS][SETUP_COLS];
    unsigned row,col,warning[SETUP_ROWS];
} SetupForm;
typedef struct {
    UINT8 buffer[4096];
    EFI_BLOCK_IO *disk;
    UINT32 media,bytes;
    SetupForm form;
} SetupSession;
static SetupSession *setup;
static void *setup_pages(UINTN bytes){
    EFI_PHYSICAL_ADDRESS base=0;
    EFI_STATUS s=BS->AllocatePages(AllocateAnyPages,EfiLoaderData,EFI_SIZE_TO_PAGES(bytes),&base);
    return EFI_ERROR(s)?NULL:(void *)(UINTN)base;
}
static void setup_page(const CHAR16 *title){
    SetupForm *form=&setup->form;
    SetMem(form,sizeof *form,0);
    for(unsigned i=0;title[i]&&i<sizeof form->title-1;i++)form->title[i]=(char)title[i];
}
static void setup_note(const CHAR16 *format,...){
    SetupForm *form=&setup->form;
    CHAR16 text[512];
    va_list ap;
    va_start(ap,format);
    VSPrint(text,sizeof text,format,ap);
    va_end(ap);
    Print(L"%s",text);
    for(const CHAR16 *s=text;*s;s++){
        unsigned i=form->row%SETUP_ROWS;
        if(*s=='\r'){form->col=0;continue;}
        if(*s=='\n'){
            form->row++;form->col=0;
            form->line[form->row%SETUP_ROWS][0]=0;
            form->warning[form->row%SETUP_ROWS]=0;
            continue;
        }
        if(*s=='\b'){
            if(form->col)form->line[i][--form->col]=0;
            continue;
        }
        if(!form->col&&*s==' ')continue;
        if(form->col>=SETUP_COLS-1)continue;
        if(ST->ConOut->Mode->Attribute==EFI_YELLOW)form->warning[i]=1;
        form->line[i][form->col++]=*s>=32&&*s<127?(char)*s:'?';
        form->line[i][form->col]=0;
    }
}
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
static void setup_panel(void){
    SetupForm *form=&setup->form;
    if(!form->title[0]||!screen_open(640,360))return;
    void *mem=AllocatePool(canvas_bytes());
    if(!mem)return;
    canvas_init(mem);
    setup_header(form->title,20);
    unsigned first=form->row>=SETUP_ROWS?form->row-SETUP_ROWS+1:0;
    int y=SETUP_FIRST;
    for(unsigned r=first;r<=form->row;r++){
        unsigned i=r%SETUP_ROWS;
        const char *s=form->line[i];
        if(!*s){y+=14;continue;}
        unsigned accent=form->warning[i]||s[0]=='>';
        if(*s=='[')setup_highlight(y);
        setup_line(y,s,accent?0xffb87f:*s=='['?0xf7f9ff:0xc7d5ea);
        y+=*s=='['?SETUP_STEP:34;
    }
    viewport=(Damage){0};
    if(y<884)present_frame(1,raster_span);
    surface=NULL;recording=NULL;
    FreePool(mem);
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
    if(!timeout)setup_panel();
    EFI_STATUS s=WaitForSingleEvent(ST->ConIn->WaitForKey,timeout);
    return s==EFI_TIMEOUT?0:EFI_ERROR(s)?27:setup_read();
}
static void setup_title(CHAR16 *heading){
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    ST->ConOut->ClearScreen(ST->ConOut);
    setup_page(heading);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTCYAN);
    Print(L"\r\n   NativeOS  " NATIVE_VERSION_W L"       /       %s\r\n\r\n",heading);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    Print(L"   Secure Boot   %s\r\n\r\n",setup_secure==1?L"On":setup_secure==0?L"Off":L"Unknown");
}
static void setup_pause(void){
    setup_note(L"   Press any key to return.\r\n");
    setup_key(0);
}
