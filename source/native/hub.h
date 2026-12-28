// External hub ports use USB class requests and a change bitmap. There is
// one interrupt IN transfer per hub. Consume it before borrowing the same
// DMA page for GET_STATUS, or use a separate address while it is posted.
static int hub_status(XSlot *h,unsigned port,UINT32 *status){
    if(h->retiring||!xctrl(h,0xa3,0,port,4))return 0;
    UINT32 st=u32le(h->data);*status=st;
    // USB 2 changes 0..4 use features 16..20. USB 3 assigns distinct
    // selectors to warm reset, link state and configuration error.
    static const UINT8 ss_features[8]={16,0,0,19,20,29,25,26};
    for(unsigned k=0;k<8;k++)if(st&(1u<<(16+k))){
        unsigned f=h->speed>=4?ss_features[k]:k<5?16+k:0;
        if(f&&!xctrl(h,0x123,f,port,0))return 0;
    }
    return 1;
}
static void hub_attach(XSlot *h,unsigned j,UINT32 st){
    if(h->retiring||!(st&1)||(st&8)||xfind(h->port,j))return;
    unsigned idx=0;
    while(idx<xc.used&&xc.slots_used[idx].port)idx++;
    if(idx>=xc.slots){h->waiting|=1u<<j;return;}
    if(!xctrl(h,0x323,4,j,0))return;
    for(unsigned k=0;k<20;k++){
        waitms(10);
        if(!hub_status(h,j,&st)||!(st&1))return;
        if(!(st&16)&&(st&2))break;
    }
    if((st&19)!=3||h->retiring)return;
    unsigned speed=h->speed>=4?4:(st&512)?2:(st&1024)?3:1;
    unsigned tt=(h->speed==3&&speed<=2)?h->slot|(j<<8):0;
    waitms(10);
    xbind(idx,h->port,j,speed,tt);
}
static void xhub_service(XSlot *h){
    unsigned mask=h->changes;h->changes=0;
    if(mask&1){
        if(!xctrl(h,0xa0,0,0,4)){h->ready=0;return;}
        unsigned changes=h->data[2];
        for(unsigned i=0;i<2;i++)if((changes>>i)&1)
            if(!xctrl(h,0x120,i,0,0)){h->ready=0;return;}
    }
    for(unsigned j=1;j<=h->ports&&!h->retiring;j++){
        unsigned bit=1u<<j;
        if(!(mask&bit)&&(!h->settle[j]||ticks()<h->settle[j]))continue;
        UINT32 st;
        if(!hub_status(h,j,&st)){h->ready=0;return;}
        XSlot *child=xfind(h->port,j);
        if((st&0x10000)||!(st&1)){
            if(child){child->retiring=1;child->pending=0;child->ready=0;xdetach(child);}
            child=NULL;h->settle[j]=0;h->waiting&=~bit;
            if(st&0x10000){xc.changes++;xc.last_port=h->port;xc.last_connected=st&1;}
        }
        if(!(st&1)||child)continue;
        if(!h->settle[j])h->settle[j]=ticks()+hz/10;
        else if(ticks()>=h->settle[j]){
            h->settle[j]=0;hub_attach(h,j,st);
        }
    }
    if(!h->retiring&&!h->pending)xinput_post(h);
}
