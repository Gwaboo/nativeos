// OS-less RTL8168H link setup. Volatile registers only.
static int phyop(unsigned reg,int write,unsigned val){
    if(chip!=RTL_XID || reg>31)return -1;
    R32(0xb8)=((0xa400u+2*reg)<<15)|(write?(0x80000000u|(val&65535)):0);
    for(int i=0;i<100;i++){
        UINT32 v=R32(0xb8);
        if(v!=0xffffffffu && (int)(v>>31)!=write)return v&65535;
        UINT64 t=ticks();while(ticks()-t<hz/100000)__asm__ volatile("pause");
    }
    return -1;
}
static void relink(void){
    if(chip!=RTL_XID)return;
    int ctrl=phyop(0,0,0);
    if(ctrl<0 || (ctrl&0x8000))return;
    // IEEE 802.3 clause 22 MMD access: auto-negotiation, EEE advertisement.
    int adv=-1;
    if(phyop(13,1,7)>=0 && phyop(14,1,60)>=0 && phyop(13,1,0x4007)>=0)
        adv=phyop(14,0,0);
    if(adv>=0 && adv!=65535 && (adv&6))
        (void)phyop(14,1,adv&~6);
    phyop(13,1,0);
    if(phyop(0,1,(ctrl&~0x0c00)|0x1200)<0)return;
}
