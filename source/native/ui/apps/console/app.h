// Load on the normal desktop file stack. Parse a private copy before
// replacing anything, and never hold a workspace handle across app events.
static int sandbox_read(const char *path,uint8_t *buffer,unsigned *bytes){
    const char *ext=path;
    for(const char *s=path;*s;s++)if(*s=='.')ext=s;
    if((!same_text(ext,".napp")&&!same_text(ext,".txt"))||!note_path(path))return 0;
    unsigned a[3],h,n=0,rev=ws_revision(0);
    if(!ws_idle()||ws_open(path,1,&h))return 0;
    int ok=!ws_stat(NULL,h,a)&&!a[2]&&a[0]&&a[0]<=NAPP_SOURCE&&(a[1]&0170000)==0100000&&
           !ws_io(h,0,0,buffer,a[0],&n)&&n==a[0];
    if(ws_close(h)||!ok||rev!=ws_revision(0))return 0;
    *bytes=n;
    return 1;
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
    if(same_text(cmd,"edit")){
        if(pad.dirty||pad.prompt){terminal_line("Save or close the current Notepad document first.");return;}
        note_reset();
        copy_text(pad.text,sizeof pad.text,sandbox_example);pad.dirty=1;
        nav_open(APP_NOTEPAD);note_status("Save a .napp or .txt copy. Launch with app run in Console.");
        return;
    }
    const uint8_t *source=(const uint8_t *)sandbox_example;
    unsigned bytes=sizeof sandbox_example-1;
    uint8_t buffer[NAPP_SOURCE];
    if(begins(cmd,"run ")){
        if(!sandbox_read(cmd+4,buffer,&bytes)){
            terminal_line("Use a readable .napp or .txt in /workspace, 1 to 4096 bytes.");
            return;
        }
        source=buffer;
    }else if(!same_text(cmd,"example")){
        terminal_line("app example | edit | run /workspace/name.napp | status | stop");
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
