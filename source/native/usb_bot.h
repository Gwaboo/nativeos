// USB Bulk-Only Transport, LUN 0. Permitted commands are non-mutating.
// Each command has its own tag. Keep payload and status buffers separate.
static int bulk_resume(XSlot *s,int in){
    unsigned ep=in?s->in:s->out;
    XRing *q=in?&s->rx:&s->tx;
    if(s->retiring||!xctrl(s,0x102,0,(ep>>1)|(in?128:0),0))return 0;
    // The stalled TD has been consumed. Reset the xHC endpoint and skip
    // the failed TD, retaining the producer cycle across a link TRB.
    unsigned target=(ep<<16)|(s->slot<<24);
    UINT64 cmd=xpush(&xc.command,0,0,(14<<10)|target);
    xwr(xc.db,0,0);
    if(xevent(cmd,33,NULL,NULL)!=1)return 0;
    cmd=xpush(&xc.command,(UINTN)&q->p[q->tail]|q->cycle,0,(16<<10)|target);
    xwr(xc.db,0,0);
    if(xevent(cmd,33,NULL,NULL)!=1)return 0;
    s->stalls++;
    return 1;
}
static int xbulk(XSlot *s,int in,UINT8 *a,unsigned len){
    if(s->retiring)return -1;
    XRing *q=in?&s->rx:&s->tx;
    UINT64 p=xpush(q,(UINTN)a,len,(1<<10)|32|4);
    xwr(xc.db,s->slot*4,in?s->in:s->out);
    unsigned left=0,code=xevent(p,32,NULL,&left);
    if((code==1||code==13)&&left<=len)return (int)(len-left);
    s->diag=code;
    if(code==6&&bulk_resume(s,in))return -2;
    return -1;
}
// 1 = successful transfer, 0 = check condition, -1 = transport error.
static int bot_request(XSlot *s,UINT8 op,UINT32 sector,unsigned len,UINT8 *out){
    if(s->retiring||len>4096||(!out&&len))return -1;
    UINT8 *a=s->data,*csw=s->input+3840;
    UINT32 tag=++s->tag;
    zero(a,31);cp(a,(const UINT8*)"USBC",4);
    for(unsigned i=0;i<4;i++){a[4+i]=tag>>(8*i);a[8+i]=len>>(8*i);}
    a[12]=len?128:0;a[15]=op;
    switch(op){
    case 0x00:case 0x03:case 0x12:a[14]=6;a[19]=len;break;
    case 0x25:a[14]=10;break;
    case 0x28:a[14]=10;put32(a+17,sector);put16(a+22,len/512);break;
    default:return -1;
    }
    s->phase=(op<<4)+1;
    if(xbulk(s,0,a,31)!=31)return -1;
    s->phase++;
    int got=len?xbulk(s,1,a,len):0;
    if(got==-1)return -1;
    s->phase++;
    // A stalled data pipe must still be followed by the command status.
    int n=xbulk(s,1,csw,13);
    if(n==-2)n=xbulk(s,1,csw,13);
    if(n!=13||!eq(csw,(const UINT8*)"USBS",4)||u32le(csw+4)!=tag||
       u32le(csw+8)>len||csw[12]>1||s->retiring)return -1;
    if(csw[12]==1)return 0;
    if(got<0||((op==0x28||op==0x25)&&((unsigned)got!=len||u32le(csw+8))))return -1;
    if(got)cp(out,a,got);
    s->diag=s->phase=0;
    return 1;
}
static int bot_sense(XSlot *s){
    UINT8 sense[18]={0};
    if(bot_request(s,3,0,18,sense)!=1)return 0;
    if((sense[0]&127)>=0x72)s->sense=((sense[1]&15)<<16)|(sense[2]<<8)|sense[3];
    else s->sense=((sense[2]&15)<<16)|(sense[12]<<8)|sense[13];
    return 1;
}
static int xcapacity(XSlot *s){
    UINT8 info[36]={0};
    int rc=bot_request(s,0x12,0,sizeof info,info);
    if(rc<0||(!rc&&!bot_sense(s)))return 0;
    for(unsigned k=0;k<8&&!s->retiring;k++){
        rc=bot_request(s,0,0,0,NULL);
        if(rc>0)rc=bot_request(s,0x25,0,8,info);
        if(rc>0){
            UINT32 last=get32(info),size=get32(info+4);
            if(last==0xffffffff||!size)return 0;
            s->capacity=((UINT64)last+1)*size;s->sector_size=size;
            return 1;
        }
        if(rc<0||!bot_sense(s)||(s->sense>>8)==0x023a)return 0;
        waitms(100);
    }
    return 0;
}
