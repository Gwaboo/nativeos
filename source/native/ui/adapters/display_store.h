// Persist positions only. Storage never supplies a framebuffer address,
// connector capability, output mode or a hardware register value.
typedef struct {
    uint32_t magic,count,scale,main;
    struct {uint32_t id,w,h;int32_t x,y;} entries[DISPLAY_MAX];
    uint32_t crc;
} DisplayPreferences;
static DisplayPreferences saved_display;
static const char layout_path[]="/workspace/.native-display";
enum { DISPLAY_PREFS_V1=0x314c5044 };
static uint32_t display_crc(const DisplayPreferences *p){
    return ~crc_feed(~0u,(const uint8_t *)p,offsetof(DisplayPreferences,crc));
}
static int display_read(DisplayPreferences *p){
    unsigned h,n=0,a[3];
    int status=ws_stat(layout_path,0,a);
    if(status==2)return 2;
    if(status||a[2]||a[0]!=sizeof *p||ws_open(layout_path,1,&h))return 1;
    int rc=ws_io(h,0,0,(uint8_t *)p,sizeof *p,&n);
    return ws_close(h)||rc||n!=sizeof *p||p->magic!=DISPLAY_PREFS_V1||
           !p->count||p->count>DISPLAY_MAX||p->scale<75||p->scale>200||
           p->scale%25||display_crc(p)!=p->crc;
}
static int recall_display(MonitorList *list){
    const DisplayPreferences *p=&saved_display;
    if(!p->count||p->count!=list->count)return 0;
    UiMonitor request[DISPLAY_MAX];
    for(unsigned i=0;i<p->count;i++){
        UiMonitor m=list->monitors[i];
        if(m.id!=p->entries[i].id||m.width!=p->entries[i].w||m.height!=p->entries[i].h)return 0;
        m.x=p->entries[i].x;m.y=p->entries[i].y;m.primary=p->main==m.id;
        request[i]=m;
    }
    if(!apply_layout(list,request,p->count))return 0;
    displays.scale=p->scale;
    return 1;
}
static int load_display(void){
    DisplayPreferences data;
    if(!ws_idle()||display_read(&data))return 0;
    saved_display=data;
    return 1;
}
static int store_display(void){
    DisplayPreferences p={.magic=DISPLAY_PREFS_V1,.count=connected.count,.scale=displays.scale};
    for(unsigned i=0;i<p.count;i++){
        UiMonitor *m=connected.monitors+i;
        if(m->primary)p.main=m->id;
        p.entries[i].id=m->id;p.entries[i].w=m->width;p.entries[i].h=m->height;
        p.entries[i].x=m->x;p.entries[i].y=m->y;
    }
    if(!p.main)return 0;
    p.crc=display_crc(&p);
    saved_display=p;
    DisplayPreferences prior;
    int rc=display_read(&prior);
    // Never truncate another file that happens to have the reserved name.
    if(rc==1)return 0;
    if(!rc&&eq((uint8_t *)&p,(uint8_t *)&prior,sizeof p))return 1;
    unsigned h,n=0;
    if(ws_open(layout_path,rc==2?2|8|32:2,&h))return 0;
    rc=ws_io(h,1,0,(uint8_t *)&p,sizeof p,&n);
    return !ws_close(h)&&!rc&&n==sizeof p&&!display_read(&prior)&&
           eq((uint8_t *)&p,(uint8_t *)&prior,sizeof p);
}
static void save_display(void){
    extern void ws_save_begin(void),ws_save_end(void);
    int ok=0;
    if(ws_idle()&&!desk.borrowed){
        ws_save_begin();
        ok=store_display();
        ws_save_end();
    }
    displays.message=ok?NULL:"Applied for this session. Could not save display preferences.";
}
