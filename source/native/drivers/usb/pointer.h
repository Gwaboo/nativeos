// Reuse the HID slot's existing page once control transfers finish.
// 0..1023 mouse DMA, 1024..1031 keyboard DMA, 2048..3071 CPU state,
// 3072 keyboard LED. Never post the same buffer twice concurrently.
enum { MOUSE_QUEUE=8, KEY_DATA=1024, MOUSE_STATE=2048 };
struct MouseInput {
    HidLayout layout;
    UINT64 posted[MOUSE_QUEUE],sample;
    unsigned depth,packet,endpoint,interval_us,buttons;
    unsigned reports,previous,rate,rejected;
};
_Static_assert(sizeof(MouseInput)<=3072-MOUSE_STATE,"HID page overlap");
static void desktop_mouse(int,int,int,int);
static void mouse_post(XSlot *s,unsigned i){
    MouseInput *m=s->mouse;
    UINT8 *data=s->data+i*m->packet;
    m->posted[i]=xpush(&s->rx,(UINTN)data,m->packet,(1<<10)|32|4);
}
static void mouse_start(XSlot *s,UsbInterface ep){
    MouseInput *m=s->mouse;
    m->packet=ep.bytes;m->endpoint=ep.in;
    m->interval_us=125u<<ep.interval;
    m->depth=1;
    if(ep.interval<=3)while(m->depth<MOUSE_QUEUE&&(m->depth+1)*m->packet<=KEY_DATA)m->depth++;
    m->sample=ticks();
    for(unsigned j=0;j<m->depth;j++)mouse_post(s,j);
    xkick(s,m->endpoint);
}
static void mouse_rates(UINT64 now){
    for(unsigned j=0;j<xhost_count;j++)for(unsigned i=0;i<xhosts[j].used;i++){
        XSlot *s=xhosts[j].slots_used[i];
        if(!s)continue;
        MouseInput *m=s->mouse;
        if(!m||!s->ready||s->retiring||now-m->sample<hz)continue;
        UINT64 elapsed=now-m->sample;
        m->rate=((UINT64)(m->reports-m->previous)*hz+elapsed/2)/elapsed;
        m->previous=m->reports;m->sample=now;
    }
}
static void mouse_input(XSlot *s,UINT64 ptr,unsigned result,unsigned left){
    MouseInput *m=s->mouse;
    for(unsigned i=0;i<m->depth;i++){
        if(ptr!=m->posted[i])continue;
        m->posted[i]=0;
        if((result!=1&&result!=13)||left>m->packet){s->ready=0;s->diag=result;return;}
        unsigned got=m->packet-left;
        const UINT8 *p=s->data+i*m->packet;
        HidMotion motion={.buttons=m->buttons};
        int ok=0;
        if(m->layout.count)ok=hid_decode(&m->layout,p,got,&motion);
        else if(got>=3){
            motion=(HidMotion){(int8_t)p[1],(int8_t)p[2],0,p[0]&7};ok=1;
        }
        // Give the buffer back before the desktop processes any input.
        mouse_post(s,i);xkick(s,m->endpoint);
        if(!ok){m->rejected++;return;}
        m->reports++;m->buttons=motion.buttons;
        if(!panel.pointer){panel.mx=screen.width/2;panel.my=screen.height/2;}
        panel.pointer=1;
        panel.mx+=motion.x;panel.my+=motion.y;
        if(panel.mx<0)panel.mx=0;
        if(panel.my<0)panel.my=0;
        if((unsigned)panel.mx>=screen.width)panel.mx=screen.width-1;
        if((unsigned)panel.my>=screen.height)panel.my=screen.height-1;
#ifdef NATIVE_OUTPUT
        output_pointer(&panel.mx,&panel.my);
#endif
        panel.buttons=m->buttons;
        desktop_mouse(panel.mx,panel.my,panel.buttons,motion.wheel);
        return;
    }
}
