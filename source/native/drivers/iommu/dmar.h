// Intel VT-d rev 4.1, sections 8.1 and 8.3. One segment, one unit and
// direct endpoints only. Record values before ExitBootServices. Never
// retain pointers into ACPI storage or infer coverage from PCI identity.
#ifndef NATIVE_DMAR_H
#define NATIVE_DMAR_H
typedef struct {
    uint64_t base,scope[4];
    unsigned all;
} VtdMap;
static inline int vtd_covers(const VtdMap *m,unsigned fn){
    return fn<256&&(m->all||((m->scope[fn/64]>>(fn%64))&1));
}
static int vtd_parse(VtdMap *out,const uint8_t *p,uint32_t size){
    if(!p||size<64||size>65536||!eq(p,(const uint8_t*)"DMAR",4)||
       u32le(p+4)!=size||!acpi_valid(p,size)||p[8]!=1||p[36]<38||p[36]>51||
       (p[37]&~1u))return 0;
    for(unsigned i=38;i<48;i++)if(p[i])return 0;
    // No second remapping unit, bridges, reserved regions, ATS or aliases.
    const uint8_t *u=p+48;
    if(u16le(u)||u16le(u+2)!=size-48||(u[4]&~1u)||u[5]||u16le(u+6))return 0;
    VtdMap m={.base=u64le(u+8),.all=u[4]};
    if(m.base<0xfed00000||m.base>=0xfee00000||(m.base&4095))return 0;
    for(unsigned at=64;at<size;at+=8){
        const uint8_t *s=p+at;
        if(size-at<8||s[1]!=8||u16le(s+2)||s[6]>31||s[7]>7)return 0;
        if(s[0]==3)continue; // IOAPIC scope never grants a DMA endpoint.
        if(s[0]!=1||s[4]||s[5])return 0;
        unsigned fn=(s[6]<<3)|s[7];
        if(vtd_covers(&m,fn))return 0;
        m.scope[fn/64]|=UINT64_C(1)<<(fn%64);
    }
    *out=m;
    return 1;
}
static VtdMap vtd_map;
static void vtd_capture(const uint8_t *p){
    static unsigned seen;
    if(!p||!eq(p,(const uint8_t*)"DMAR",4))return;
    if(seen++||!vtd_parse(&vtd_map,p,u32le(p+4)))vtd_map=(VtdMap){0};
}
#endif
