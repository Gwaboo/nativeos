// Rolling Native allocation history, in 4 KiB pages. Use a local scale
// with at least 128 KiB of range so small device allocations stay visible.
static void draw_ram(const Panel *p,int all){
    int dirty=all||p->ram_free!=previous.ram_free||p->points!=previous.points;
    for(unsigned i=0;!dirty&&i<HISTORY;i++)dirty=p->ram[i]!=previous.ram[i];
    if(!dirty)return;
    char val[48];
    box(75,692,460,193,BG);
    uint64_t now=p->ram[HISTORY-1];
    append_text(decimal(val,(unsigned)((100*now+128)/256))," MiB");
    label(80,738,292,34,FG,val);
    append_text(capacity(val,p->ram_free*4096,0)," free");
    label(296,738,532,24,MUTED,val);
    unsigned first=p->points?HISTORY-p->points:HISTORY-1;
    uint64_t lo=now,hi=now;
    for(unsigned i=first;i<HISTORY;i++){
        if(p->ram[i]<lo)lo=p->ram[i];
        if(p->ram[i]>hi)hi=p->ram[i];
    }
    uint64_t pad=(hi-lo)/6+1;
    if(hi-lo<30)pad=(32-hi+lo)/2;
    lo=lo>pad?lo-pad:0;hi+=pad;
    int floor=854;
    for(int j=0;j<3;j++)box(80,floor-j*43,426,1,RULE);
    for(int j=0;j<5;j++)box(80+j*106,floor-86,1,86,0x172535);
    int old=0;
    for(unsigned i=first*424/60;i<=424;i++){
        unsigned u=i*60/424,v=i*60%424;
        if(u<first){u=first;v=0;}
        unsigned k=u<60?u+1:u;
        uint64_t h=(p->ram[u]-lo)*(424-v)+(p->ram[k]-lo)*v;
        int y=floor-(int)(h*86/((hi-lo)*424));
        if(y<floor)box(80+i,y+1,1,floor-y,0x103138);
        if(!old)old=y;
        int top=y<old?y:old,bottom=y>old?y:old;
        box(80+i,top-1,1,bottom-top+3,GREEN);old=y;
    }
    box(502,old-3,6,7,GREEN);
}
static void draw_volumes(const Panel *p,int all){
    char val[56];
    for(unsigned i=0;i<4;i++){
        if(!all&&previous.total[i]==p->total[i]&&previous.available[i]==p->available[i]&&
            previous.drive[i]==p->drive[i]&&previous.state[i]==p->state[i])continue;
        int y=731+46*i;
        uint64_t total=p->total[i],avail=p->available[i];
        box(591,y-32,933,42,BG);
        if(i>=2&&!p->drive[i])continue;
        if(i<2)append_text(val,i?"EFI":"Workspace");
        else if(p->state[i]&&p->state[i]!=3){
            number(append_text(val,"USB port "),p->drive[i]);
        }else{
            char *q=append_text(val,"/usb");
            if(p->drive[i]>1)q=number(q,p->drive[i]);
            append_text(q,p->state[i]==3?"  RW":"  RO");
        }
        label(596,y,818,26,i>=2?GREEN:FG,val);
        if(!total||avail>total||(p->state[i]&&p->state[i]!=3)){
            const char *status=p->state[i]==1?"Device not ready":p->state[i]==2?"Not mounted":p->state[i]==4?"Safe to remove":"Unavailable";
            label(830,y,1290,24,WARM,status);
            if(total){capacity(val,total,0);label(1340,y,1520,25,MUTED,val);}
            continue;
        }
        unsigned pct=(unsigned)(((total-avail)*100+total/2)/total);
        box(830,y-15,140,8,RULE);
        box(830,y-15,(int)(140*(total-avail)/total),8,pct>=95?WARM:i<2?BLUE:GREEN);
        append_text(number(val,pct),"%");label(987,y,1078,24,FG,val);
        capacity(val,avail,i==1);label(1100,y,1322,25,FG,val);
        capacity(val,total,i==1);label(1340,y,1524,25,MUTED,val);
    }
}
