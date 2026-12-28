// 8265 DQA command queue 0, FIFO 7. Only three NVM cache reads are
// posted. No NVM write opcode, arbitrary memory commands or RF traffic.
static int iwl_scheduler(unsigned reported){
    unsigned base=iwl_peripheral(0xa02c00);
    wifi.scd=base;
    if(!base||base!=reported||(base&3)||base>0xfff000)return 0;
    // Clear scheduler context, transmit status and translation table.
    IW(0x410)=base+0x600;
    for(unsigned i=0x600;i<0x81c;i+=4)IW(0x418)=0;
    iwl_write_peripheral(0xa02c08,(UINTN)(wifi.dma+IWL_BC*4096)>>10);
    iwl_write_peripheral(0xa02e54,0);
    iwl_write_peripheral(0xa02d0c,1u<<19);
    iwl_write_peripheral(0xa02e48,iwl_peripheral(0xa02e48)&~1u);
    IW(0x460)=0;
    iwl_write_peripheral(0xa02c68,0);
    IW(0x410)=base+0x604;
    IW(0x418)=0x00400040; // window and frame limit = 64
    iwl_write_peripheral(0xa02d0c,0x017f001f);
    iwl_write_peripheral(0xa02e54,1);
    iwl_write_peripheral(0xa02c10,0xff);
    for(unsigned i=0;i<8;i++)IW(0x1d00+32*i)=0x80000008;
    IW(0x1e98)|=2;
    return 1;
}
// One short command fits in the first transfer buffer. Each response
// gets a distinct page until shutdown. No wraparound or buffer recycling.
static const UINT8 *iwl_nvm(unsigned section,unsigned size){
    if(wifi.commands>=3||size>256||!size)return NULL;
    unsigned index=wifi.commands++;
    UINT8 *cmd=wifi.dma+2048+64*index;
    UINT8 *tfd=wifi.dma+4096*IWL_TX+128*index;
    zero(cmd,64);zero(tfd,128);
    cmd[0]=0x88;cmd[2]=index;
    // The firmware returns a short last chunk. Request the standard
    // 2 KiB read and require the complete prefix used by the caller.
    cmd[6]=section;cmd[11]=8;
    tfd[3]=1;
    *(UINT32 *)(tfd+4)=(UINTN)cmd;
    tfd[8]=12<<4;
    fence();IW(0x460)=index+1;
    volatile UINT16 *closed=(void *)(wifi.dma+1024);
    UINT64 until=ticks()+hz/4;
    do{
        unsigned bits=IW(8);wifi.csr|=bits;
        if(bits&0x22000000)return NULL;
        if(bits){IW(8)=bits;if(bits&0x80000008)IW(16)=0x40030000;}
        unsigned count=*closed&4095;
        fence();
        if(count>IWL_RX_PAGES-8||count<wifi.events)return NULL;
        while(wifi.events<count){
            const UINT8 *p=wifi.dma+IWL_RX*4096+4096*wifi.events++;
            unsigned len=iwl_le(p)&0x3fff;
            if(len<4||len>4092)return NULL;
            wifi.last=u16le(p+4);
            if(p[4]!=0x88)continue;
            wifi.seq=u16le(p+6);wifi.pkt_len=len;
            if(wifi.seq!=index)continue;
            if(len<12||(p[5]&0x40))return NULL;
            // API 36 on the 8265 returned 0x5a01 for SW section 1.
            // Only the low byte identifies these sections. Require the
            // matching command sequence, opcode, offset, status and length.
            wifi.nvm_status=u16le(p+14);wifi.section=p[12];wifi.bytes=u16le(p+10);
            if(wifi.nvm_status||u16le(p+8)||wifi.bytes<size||wifi.bytes>2048||
               len<12+wifi.bytes||wifi.section!=section)return NULL;
            wifi.replies++;
            return p+16;
        }
        clock_arm(hz/200);clock_wait(1);clock_arm(0);
    }while(ticks()<until);
    return NULL;
}
static void iwl_inventory(unsigned reported){
    if(!iwl_scheduler(reported)){wifi.status="INIT / scheduler mismatch";return;}
    const UINT8 *sw=iwl_nvm(1,4);
    if(!sw){wifi.status="INIT / NVM unavailable";return;}
    wifi.nvm=iwl_le(sw);
    const UINT8 *phy=iwl_nvm(12,8);
    if(!phy){wifi.status="INIT / no antenna data";return;}
    wifi.txant=phy[3]&15;wifi.rxant=phy[3]>>4;
    const UINT8 *reg=iwl_nvm(3,51*2);
    if(!reg){wifi.status="INIT / no channel data";return;}
    for(unsigned i=0;i<51;i++)if(u16le(reg+2*i)&1)wifi.channels[i>=14]++;
    wifi.status="Radio initialized / offline";
}
