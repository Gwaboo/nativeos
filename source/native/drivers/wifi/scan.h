// API 36, UMAC v7 passive scan. Respect both NVM and the current
// firmware channel profile. No directed probes, AP selection or TX data.
static unsigned iwl_channel(unsigned i){
    return i<14?i+1:i<42?36+4*(i-14):149+4*(i-42);
}
static void iwl_scan_start(void){
    UINT32 q=0;
    wifi.status="Scan / DQA setup";
    if(!iwl_runtime_cmd(0x500,&q,sizeof q))return;
    IW(0x460)=1u<<8;
    UINT8 queue[12]={0,1,8,1,1,0,5,64};
    wifi.status="Scan / auxiliary queue";
    if(!iwl_runtime_cmd(0x1d,queue,sizeof queue))return;
    UINT8 station[48]={[2]=255,[3]=255,[4]=4,[16]=1,[35]=4,[40]=2};
    wifi.status="Scan / auxiliary station";
    if(!iwl_runtime_cmd(0x18,station,sizeof station)||wifi.pkt_len<8||
       (iwl_le(wifi.response)&255)!=1)return;
    // GET_CURRENT, without a country override. Unknown or empty profiles
    // stop before any scan. This part uses the v3 response layout.
    UINT8 mcc[28]={'Z','Z',16};
    wifi.status="Scan / regulatory profile";
    if(!iwl_runtime_cmd(0xc8,mcc,sizeof mcc)||wifi.pkt_len<20)return;
    const UINT8 *profile=wifi.response;
    unsigned count=iwl_le(profile+12);
    wifi.profile=iwl_le(profile);
    if(wifi.profile>1||!count||count>(wifi.pkt_len-20)/4)return;
    // Intel 8265-36 declares 52 slots, 51 mapped NVM channel entries.
    enum { CAP=52, TAIL=48+CAP*8, SIZE=TAIL+12+528+20*34 };
    UINT8 cfg[36+CAP]={0};
    unsigned n=0;
    for(unsigned i=0;i<count&&i<51;i++)
        if((wifi.permitted&(1ULL<<i))&&(iwl_le(profile+16+4*i)&1))
            cfg[36+n++]=iwl_channel(i);
    if(!n)return;
    wifi.scan_channels=n;
    UINT32 setup[4]={0x2ef01u|(n<<26),wifi.txant,wifi.rxant,0x0fff0fff};
    cp(cfg,(UINT8 *)setup,sizeof setup);
    cfg[24]=10;cfg[25]=110;cfg[26]=44;cfg[27]=90;
    // Locally administered listen-only scan identity. No probe template.
    cfg[28]=2;cfg[33]=1;cfg[34]=1;
    wifi.status="Scan / channel setup";
    if(!iwl_runtime_cmd(0x10c,cfg,sizeof cfg))return;
    UINT8 request[SIZE]={0};
    request[8]=2; // high priority
    request[12]=0x2c;request[13]=0x20; // passive, pass all, report iteration, adaptive dwell
    request[16]=10;request[17]=110;request[18]=44;
    request[19]=2;request[20]=10;request[22]=44;request[23]=1;
    request[40]=2;request[45]=n;
    for(unsigned i=0;i<n;i++){
        request[48+i*8+4]=cfg[36+i];request[48+i*8+5]=1;
    }
    request[TAIL+2]=1;
    wifi.status="Scan request failed";
    if(!iwl_runtime_cmd(0x10d,request,sizeof request))return;
    zero((UINT8 *)&wlan,sizeof wlan);
    wifi.scanning=1;wifi.scan_end=ticks()+hz*10;
    wifi.status="Listening for networks";
}
static void iwl_beacon(const UINT8 *p,unsigned n){
    if(n<44)return;
    unsigned len=u16le(p);
    if(len<36||len>n-8||(iwl_le(p+4+len)&3)!=3)return;
    const UINT8 *f=p+4;
    if(f[0]!=0x80&&f[0]!=0x50)return;
    unsigned privacy=(f[34]>>4)&1;
    for(unsigned i=36;i+2<=len;){
        unsigned id=f[i],size=f[i+1];i+=2;
        if(size>len-i)return;
        if(id==0){
            if(!size||size>32||wlan.count==WLAN_LIMIT)return;
            for(unsigned k=0;k<size;k++)if(f[i+k]<32||f[i+k]>126)return;
            for(unsigned j=0;j<wlan.count;j++){
                WlanEntry *a=wlan.list+j;
                if(a->privacy==privacy&&eq((const UINT8 *)a->name,f+i,size)&&!a->name[size])return;
            }
            WlanEntry *a=wlan.list+wlan.count++;
            cp((UINT8 *)a->name,f+i,size);a->name[size]=0;
            a->channel=wifi.rx_channel;a->privacy=privacy;
            return;
        }
        i+=size;
    }
}
static UINT64 wifi_delay(UINT64 now,UINT64 delay){
    if(!wifi.scanning)return delay;
    if(wifi.seen!=wifi_irqs||now>=wifi.next)return 0;
    return wifi.next-now<delay?wifi.next-now:delay;
}
static void wifi_service(void){
    if(!wifi.scanning||wifi_delay(ticks(),1))return;
    wifi.seen=wifi_irqs;wifi.next=ticks()+hz/50;
    const UINT8 *p;
    while((p=iwl_next(0))){
        unsigned n=wifi.pkt_len-4;
        if(wifi.last==0xc0&&n>=24)wifi.rx_channel=u16le(p+30);
        if(wifi.last==0xc1){wifi.scan_frames++;iwl_beacon(p+8,n);}
        if((wifi.last&255)==15&&n>=8){
            wifi.scan_status=p[14];
            wifi.status=wifi.scan_status==1?"Scan complete":"Scan stopped";
            wifi_quiesce();return;
        }
    }
    if(wifi.csr&0x22000000)wifi.status="Scan / device error";
    else if(ticks()>=wifi.scan_end)wifi.status="Scan timed out";
    else if(wifi.events>=IWL_RX_PAGES-8)wifi.status="Scan buffer full";
    else if(iwl_radio_on())return;
    wifi_quiesce();
}
