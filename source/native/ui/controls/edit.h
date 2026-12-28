// One selection/caret per field. Clipboard contains only explicit local copies.
typedef struct {unsigned pos,anchor,overwrite;} Editor;
static char clipboard[8193];
static void edit_reset(Editor *e,const char *s,int select){
    e->pos=str_count(s);e->anchor=select?0:e->pos;e->overwrite=0;
}
static unsigned word_edge(const char *s,unsigned at,int right){
    if(right){
        while(s[at]&&s[at]!=' ')at++;
        while(s[at]==' ')at++;
    }else{
        while(at&&s[at-1]==' ')at--;
        while(at&&s[at-1]!=' ')at--;
    }
    return at;
}
static void line_edit(Editor *e,char *s,unsigned cap,int key,int mods){
    unsigned n=str_count(s);
    if(e->pos>n||e->anchor>n)edit_reset(e,s,0);
    unsigned lo=e->pos,hi=e->anchor;
    if(lo>hi){lo=e->anchor;hi=e->pos;}
    int ctrl=mods&MOD_CTRL,shift=mods&MOD_SHIFT;
    if(mods&(MOD_ALT|MOD_GUI))return;
    if(ctrl&&key==HID_A){edit_reset(e,s,1);return;}
    if(key==HID_HOME||key==HID_END||key==HID_RIGHT||key==HID_LEFT){
        if(key==HID_HOME)e->pos=0;
        else if(key==HID_END)e->pos=n;
        else if(!shift&&lo!=hi)e->pos=key==HID_RIGHT?hi:lo;
        else if(ctrl)e->pos=word_edge(s,e->pos,key==HID_RIGHT);
        else if(key==HID_RIGHT&&e->pos<n)e->pos++;
        else if(key==HID_LEFT&&e->pos)e->pos--;
        if(!shift)e->anchor=e->pos;
        return;
    }
    if(key==HID_INSERT&&!ctrl&&!shift){e->overwrite^=1;return;}
    char ch[2]={hid_char(key,mods),0};
    const char *insert="";
    if(ctrl&&(key==HID_C||key==HID_X||key==HID_INSERT)){
        if(lo==hi)return;
        if(hi-lo>=sizeof clipboard)return;
        for(unsigned i=lo;i<hi;i++)clipboard[i-lo]=s[i];
        clipboard[hi-lo]=0;
        if(key!=HID_X)return;
    }else if((ctrl&&key==HID_V)||(shift&&key==HID_INSERT)){
        if(!*clipboard)return;
        if(cap<=512)for(const char *p=clipboard;*p;p++)if(*p<32)return;
        insert=clipboard;
    }else if(key==HID_BACKSPACE||key==HID_DELETE){
        if(lo==hi){
            if(key==HID_BACKSPACE&&lo)lo=ctrl?word_edge(s,lo,0):lo-1;
            else if(key==HID_DELETE&&hi<n)hi=ctrl?word_edge(s,hi,1):hi+1;
            else return;
        }
    }else if(cap>512&&!ctrl&&(key==HID_ENTER||key==HID_KP_ENTER||key==HID_TAB)){
        insert=key==HID_TAB?"    ":"\n";
    }else if(ch[0]&&!ctrl){
        insert=ch;
        if(e->overwrite&&lo==hi&&hi<n)hi++;
    }else return;
    unsigned m=str_count(insert),dest=lo+m;
    if(dest+n-hi>=cap)return;
    if(dest>hi){
        for(unsigned i=n+1;i>hi;i--)s[dest+i-1-hi]=s[i-1];
    }else if(dest<hi)for(unsigned i=hi;i<=n;i++)s[dest+i-hi]=s[i];
    for(unsigned i=0;i<m;i++)s[lo+i]=insert[i];
    e->pos=e->anchor=dest;
}
// Draw selection and caret with the same advance metrics as the renderer.
static int edit_advance(unsigned char c,int em){
    unsigned g=c<32||c>126?31:c-32;
    return em>=11&&em<=14?glyphs[(em-10)*96+g].advance:glyphs[g].advance*em;
}
static void draw_edit(Editor e,const char *s,int x,int y,int end,int size,int active){
    int em=px(size),scale=dx(end)-dx(x)-5;
    unsigned n=str_count(s);
    if(e.pos>n||e.anchor>n)edit_reset(&e,s,0);
    int a=0,b=0;
    for(unsigned i=0;i<e.pos;i++)a+=edit_advance(s[i],em);
    for(unsigned i=0;i<e.anchor;i++)b+=edit_advance(s[i],em);
    while(a>scale*64&&*s){
        int w=edit_advance(*s++,em);a-=w;b-=w;
    }
    int left=dx(x),top=dy(y)-em;
    a=left+(a+32)/64;b=clamp_value(left+b/64,left,dx(end));
    if(active&&a!=b)emit_op(a<b?a:b,top,a<b?b-a:a-b,em+4,FILL,0,display_color(0x3b5985));
    label(x,y,end,size,FG,s);
    if(active)emit_op(a,top,e.overwrite?3:1,em+3,FILL,0,display_color(DESK_ACCENT));
}
