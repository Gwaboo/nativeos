// SDHCI, one owner and one outstanding sector. The controller signals
// command, FIFO and transfer completion through the same GIC line.
static void sd_sleep(uint64_t until){
    __asm__ volatile("msr cntp_cval_el0,%0; msr cntp_ctl_el0,%1; isb; wfi"
        ::"r"(until),"r"(1UL):"memory");
}
static void delay_us(unsigned us){
    uint64_t end=counter()+us*hz/1000000;
    while(counter()<end)sd_sleep(end);
}
static int sd_wait(unsigned mask){
    uint64_t end=counter()+hz/2;
    for(;;){
        __asm__ volatile("msr daifset,#2":::"memory");
        unsigned flags=sd_events;
        int done=(flags&(mask|0xffff8000u))||counter()>=end;
        if(done)sd_events&=~mask;
        else sd_sleep(end);
        __asm__ volatile("msr daifclr,#2; isb":::"memory");
        if(done)return !(flags&0xffff8000u)&&(flags&mask);
    }
}
enum { R1=26,R1B=27,R2=9,R3=2,DATA=32 };
static int command(unsigned cmd,unsigned arg,unsigned response){
    if(read32(hw.sd+0x24)&1)return 0;
    sd_events=0;
    write32(hw.sd+8,arg);
    write32(hw.sd+12,(cmd<<24)|(response<<16)|(cmd==17?16:0));
    if(!sd_wait(1))return 0;
    return response!=R1B||sd_wait(2);
}
static int sd_clock(unsigned div){
    unsigned clk=(14u<<16)|((div&255)<<8)|((div&768)>>2)|1;
    write32(hw.sd+0x2c,clk);
    delay_us(2000);
    if(!(read32(hw.sd+0x2c)&2))return 0;
    write32(hw.sd+0x2c,clk|4);
    delay_us(1000);
    return 1;
}
static unsigned block_shift;
static int sd_start(void){
    uintptr_t p=hw.sd;
    if(!p||!hw.sd_irq||!hw.cpu||!hw.gic||!(read32(p+0x24)&(1<<16)))return 0;
    write32(p+0x2c,1<<24);
    delay_us(5000);
    if(read32(p+0x2c)&(1<<24))return 0;
    write32(p+0x28,0xf00);
    unsigned mhz=(read32(p+0x40)>>8)&255;
    if(!mhz)mhz=200;
    if(!sd_clock((mhz*5+3)/4))return 0;
    *(volatile uint8_t *)(hw.gic+0x800+hw.sd_irq)=1;
    enable(hw.sd_irq);
    write32(p+0x30,~0u);
    write32(p+0x34,0x03ff0033);
    write32(p+0x38,0x03ff0033);
    if(!command(0,0,0)||!command(8,0x1aa,R1)||(read32(p+16)&4095)!=0x1aa)return 0;
    uint64_t end=counter()+hz;
    do{
        if(!command(55,0,R1)||!command(41,0x40ff8000,R3))return 0;
        if(read32(p+16)&0x80000000)break;
        if(counter()>=end)return 0;
        delay_us(10000);
    }while(1);
    block_shift=read32(p+16)&0x40000000?0:9;
    if(!command(2,0,R2)||!command(3,0,R1))return 0;
    uint32_t rca=read32(p+16)&0xffff0000;
    return rca&&command(7,rca,R1B)&&(!block_shift||command(16,512,R1))&&sd_clock((mhz+49)/50);
}
static int sector(int wr,uint32_t lba,uint8_t *buf){
    if(read32(hw.sd+0x24)&3)return 0;
    write32(hw.sd+4,512|(1u<<16));
    if(!command(wr?24:17,lba<<block_shift,R1|DATA)||!sd_wait(wr?16:32))return 0;
    for(int i=0;i<512;i+=4){
        uint32_t data;
        if(wr){memcpy(&data,buf+i,4);write32(hw.sd+32,data);}
        else{data=read32(hw.sd+32);memcpy(buf+i,&data,4);}
    }
    return sd_wait(2);
}
// Only the dedicated second FAT32 partition in an image we created is writable.
static uint32_t base_lba,volume_sectors;
static uint32_t little32(const uint8_t *p){
    uint32_t n;memcpy(&n,p,4);return n;
}
int pi_volume(void){
    uint8_t b[512];
    if(!hw.workspace||!sd_start()||!sector(0,0,b))return 0;
    if(memcmp(b+384,"NativeOS Pi v1",14)||b[510]!=85||b[511]!=170||
       b[450]!=12||b[466]!=12||little32(b+454)!=2048||little32(b+458)!=131072||
       little32(b+462+8)!=133120||little32(b+462+12)!=262144)return 0;
    for(int i=478;i<510;i++)if(b[i])return 0;
    if(!sector(0,133120,b)||memcmp(b+71,"NATIVEPI   ",11)||little32(b+32)!=262144||
       b[11]||b[12]!=2||b[510]!=85||b[511]!=170)return 0;
    base_lba=133120;
    volume_sectors=262144;
    return 1;
}
int pi_blocks(int wr,uint32_t first,unsigned count,uint8_t *p){
    if(!p||!count||first>=volume_sectors||count>volume_sectors-first)return 0;
    for(unsigned i=0;i<count;i++)if(!sector(wr,base_lba+first+i,p+512*i)){
        volume_sectors=0;
        return 0;
    }
    return 1;
}
