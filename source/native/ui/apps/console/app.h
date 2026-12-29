// Load on the normal desktop file stack. Parse a private copy before
// replacing anything, and never hold a workspace handle across app events.
static unsigned program_read(const char *path,uint8_t *buffer,unsigned limit){
    unsigned a[3],h,n=0,rev=ws_revision(0);
    if(!ws_idle()||ws_open(path,1,&h))return 0;
    int ok=!ws_stat(NULL,h,a)&&!a[2]&&a[0]&&a[0]<=limit&&(a[1]&0170000)==0100000&&
           !ws_io(h,0,0,buffer,a[0],&n)&&n==a[0];
    if(ws_close(h)||!ok||rev!=ws_revision(0))return 0;
    return n;
}
static unsigned sandbox_read(const char *path,uint8_t *buffer){
    const char *ext=path;
    for(const char *s=path;*s;s++)if(*s=='.')ext=s;
    if((!same_text(ext,".napp")&&!same_text(ext,".txt"))||!note_path(path))return 0;
    return program_read(path,buffer,NAPP_SOURCE);
}
#ifdef NATIVE_X64_HOST
#include "apps/x64/image.h"
// Apps and drivers use the same snapshot. Callers own the temporary pages
// after successful validation. No workspace handle survives this call.
static uint8_t *terminal_image(const char *path,unsigned *length,unsigned *entry){
    if(desk.borrowed)return NULL;
    if(!nx64_path(path)){terminal_line("Choose a .nx64 program under Home.");return NULL;}
    uint64_t base=pages_get((NX64_CAP+4095)/4096,0);
    if(!base){terminal_line("Insufficient memory.");return NULL;}
    uint8_t *file=(void *)(uintptr_t)base;
    unsigned n=program_read(path,file,NX64_CAP);
    if(!nx64_image(file,n,entry)){
        pages_put(base);
        terminal_line(n?"Invalid NX64 image.":"Unreadable, changed or oversized .nx64 file.");
        return NULL;
    }
    *length=n-NX64_HEADER;
    return file;
}
static void terminal_nx64(const char *path){
    unsigned length,entry;
    uint8_t *file=terminal_image(path,&length,&entry);
    if(!file)return;
    int value=0;
    int rc=native_x64_run(file+NX64_HEADER,length,entry,&value);
    pages_put((uintptr_t)file);
    char line[60];
    if(rc==NX64_OPENED)terminal_line("Started x86-64 window.");
    else if(rc==NX64_RETURNED){
        if(*nx_output)terminal_line(nx_output);
        char *out=append_text(line,"x86-64 returned ");
        if(value<0)*out++='-';
        number(out,value<0?0u-(unsigned)value:(unsigned)value);
        terminal_line(line);
    }else terminal_line(nx_reason?nx_reason:"x86-64 unavailable.");
}
#endif
static void terminal_app_help(void){
    terminal_line("app example | edit | run /workspace/name.napp | status | stop");
#if defined(NATIVE_TINYCC) && defined(NATIVE_X64_WINDOWS)
    terminal_line("app c    Open the C window example in Notepad");
#endif
#ifdef NATIVE_X64_HOST
    terminal_line("app run /workspace/name.nx64    Run a native x86-64 program");
#endif
}
static void terminal_app(const char *cmd){
    if(desk.borrowed)return;
    char line[78];
    if(same_text(cmd,"stop")){
        sandbox_stop();terminal_line("Local app stopped.");return;
    }
    if(same_text(cmd,"status")){
        if(!sandbox.active){terminal_line("No local app running.");return;}
        append_text(append_text(line,"Running    "),sandbox.program.title);
        terminal_line(line);
        number(append_text(line,"Dropped keys    "),sandbox.dropped);terminal_line(line);
        return;
    }
    int demo=0;
#if defined(NATIVE_TINYCC) && defined(NATIVE_X64_WINDOWS)
    demo=same_text(cmd,"c");
#endif
    if(demo||same_text(cmd,"edit")){
        if(pad.dirty||pad.prompt){terminal_line("Save or close the current Notepad document first.");return;}
        note_reset();
#if defined(NATIVE_TINYCC) && defined(NATIVE_X64_WINDOWS)
        if(demo){
            copy_text(pad.text,sizeof pad.text,tiny_window_demo);
            pad.source=pad.dirty=1;
            nav_open(APP_NOTEPAD);note_status("C window sample    /    Run > Run x86-64");
            return;
        }
#endif
        copy_text(pad.text,sizeof pad.text,sandbox_example);pad.dirty=1;
        nav_open(APP_NOTEPAD);note_status("Save a .napp or .txt copy. Launch with app run in Console.");
        return;
    }
    const uint8_t *source=(const uint8_t *)sandbox_example;
    unsigned bytes=sizeof sandbox_example-1;
    uint8_t buffer[NAPP_SOURCE];
    if(begins(cmd,"run ")){
#ifdef NATIVE_X64_HOST
        if(nx64_name(cmd+4)){terminal_nx64(cmd+4);return;}
#endif
        bytes=sandbox_read(cmd+4,buffer);
        if(!bytes){
            terminal_line("Use a readable .napp or .txt in /workspace, 1 to 4096 bytes.");
            return;
        }
        source=buffer;
    }else if(!same_text(cmd,"example")){
        terminal_app_help();
        return;
    }
    NappProgram candidate;
    unsigned error=napp_parse(&candidate,source,bytes);
    if(error){
        number(append_text(line,"Invalid NAPP 1 program at line "),error);
        terminal_line(line);return;
    }
    if(!hz){terminal_line("Clock unavailable.");return;}
    sandbox_activate(&candidate);
    terminal_line("Started local app.");
}
