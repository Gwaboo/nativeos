// One selection/caret per field. Clipboard contains only explicit local copies.
typedef struct {unsigned pos,anchor,overwrite;} Editor;
static char clipboard[512];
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
    int ctrl=mods&17,shift=mods&34;
    if(mods&0xcc)return;
    if(ctrl&&key==4){edit_reset(e,s,1);return;}
    if(key==74||key==77||key==79||key==80){
        if(key==74)e->pos=0;
        else if(key==77)e->pos=n;
        else if(!shift&&lo!=hi)e->pos=key==79?hi:lo;
        else if(ctrl)e->pos=word_edge(s,e->pos,key==79);
        else if(key==79&&e->pos<n)e->pos++;
        else if(key==80&&e->pos)e->pos--;
        if(!shift)e->anchor=e->pos;
        return;
    }
    if(key==73&&!ctrl&&!shift){e->overwrite^=1;return;}
    char ch[2]={hid_char(key,mods),0};
    const char *insert="";
    if(ctrl&&(key==6||key==27||key==73)){
        if(lo==hi)return;
        for(unsigned i=lo;i<hi;i++)clipboard[i-lo]=s[i];
        clipboard[hi-lo]=0;
        if(key!=27)return;
    }else if((ctrl&&key==25)||(shift&&key==73)){
        if(!*clipboard)return;
        insert=clipboard;
    }else if(key==42||key==76){
        if(lo==hi){
            if(key==42&&lo)lo=ctrl?word_edge(s,lo,0):lo-1;
            else if(key==76&&hi<n)hi=ctrl?word_edge(s,hi,1):hi+1;
            else return;
        }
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
