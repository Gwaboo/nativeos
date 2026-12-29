// Once the runtime image is resident the 128 KiB service stage is free.
// A parked command keeps its page until its matching reply arrives.
static int iwl_runtime_cmd(unsigned code,const void *data,unsigned bytes){
    unsigned idx=wifi.commands,wide=code>255,h=wide?8:4,n=h+bytes;
    if(idx>=255||bytes>4096-h||!iwl_radio_on())return 0;
    UINT32 ticket=iwl_command_begin(ticks_ms(250));
    if(!ticket)return 0;
    wifi.response=NULL;
    UINT8 *cmd=wifi.dma+(1+idx%32)*4096;
    UINT8 *tfd=wifi.dma+4096*IWL_TX+128*idx;
    zero(cmd,h);zero(tfd,128);
    cmd[0]=code;cmd[1]=code>>8;cmd[2]=idx;
    if(wide){cmd[4]=bytes;cmd[5]=bytes>>8;}
    cp(cmd+h,data,bytes);
    // TB0 is the first 20 bytes. TB1 contains the remainder.
    unsigned first=n>20?20:n;
    tfd[3]=1+(n>first);
    *(UINT32 *)(tfd+4)=(UINTN)cmd;
    *(UINT16 *)(tfd+8)=first<<4;
    if(n>first){
        UINT32 addr=(UINTN)(cmd+first);
        cp(tfd+10,(const UINT8 *)&addr,4);
        *(UINT16 *)(tfd+14)=(n-first)<<4;
    }
    dma_publish32(&IW(0x460),++wifi.commands);
    const UINT8 *p=iwl_reply(ticket,code);
    if(!p)return 0;
    wifi.response=p+8;wifi.ack++;return 1;
}
static int iwl_paging(const IwlBundle *fw){
    if(!fw->css.length||fw->css.length>4096||!fw->paged||
       fw->paged!=fw->pages.length||fw->paged>40*4096||(fw->paged&4095))return 0;
    // The adapter can fetch any of these pages until the radio stops,
    // including after the command itself has completed.
    if(!channel_live(&iwl_rx)||!channel_begin(&iwl_pages,0))return 0;
    UINT8 *pages=wifi.dma+IWL_PAGE_BASE*4096;
    cp(pages,fw->css.bytes,fw->css.length);
    iwl_stage(pages+4096,fw->pages.bytes,fw->paged);
    unsigned groups=(fw->paged+32767)>>15,last=(fw->paged>>12)-8*(groups-1);
    UINT32 layout[36]={0x300|last,15,groups,(UINTN)pages>>12};
    for(unsigned i=0;i<groups;i++)layout[4+i]=layout[3]+1+i*8;
    return iwl_runtime_cmd(0x14f,layout,sizeof layout);
}
static void iwl_scan_start(void);
static void iwl_runtime(const IwlBundle *fw){
    wifi.status="Runtime / paging failed";
    if(!iwl_paging(fw)||!fw->calib[0])return;
    UINT32 tx=wifi.txant&(fw->phy>>16)&15,rx=wifi.rxant&(fw->phy>>20)&15;
    wifi.status="Runtime / antenna setup";
    if(!tx||!rx||!iwl_runtime_cmd(0x98,&tx,4))return;
    wifi.status="Runtime / calibration transfer";
    for(unsigned kind=1;kind<=5;kind++)for(unsigned i=0;i<wifi.cal_count;i++){
        const UINT8 *p=wifi.cal+wifi.record[i];
        if(u16le(p)==kind&&!iwl_runtime_cmd(0x6c,p,u16le(p+2)+4))return;
    }
    UINT32 params[3]={(fw->phy&~0xff0000u)|(tx<<16)|(rx<<20),
                      iwl_le(fw->calib[0]),iwl_le(fw->calib[0]+4)};
    wifi.status="Runtime / PHY setup";
    if(!iwl_runtime_cmd(0x6a,params,sizeof params))return;
    wifi.quota_v2=fw->quota_v2;wifi.dynamic_quota=fw->dynamic_quota;
    wifi.runtime_ok=1;wifi.status="Runtime ready / offline";
    if(wifi.want_scan)iwl_scan_start();
}
