// Read ACPI before the boot-services handoff. Only enable the exact
// byte-wide I/O reset mechanism verified on this OptiPlex.
extern void ws_disable(void);
static UINT8 reset_value;
static int acpi_valid(const UINT8 *b,UINT32 n){
    if(!b||n<20||n>1024*1024)return 0;
    UINT8 sum=0;
    for(UINT32 i=0;i<n;i++)sum+=b[i];
    return sum==0;
}
static void reset_prepare(EFI_SYSTEM_TABLE *sys){
    EFI_GUID acpi=ACPI_20_TABLE_GUID;
    for(UINTN i=0;i<sys->NumberOfTableEntries;i++){
        EFI_CONFIGURATION_TABLE *t=&sys->ConfigurationTable[i];
        if(!eq((UINT8*)&t->VendorGuid,(UINT8*)&acpi,16))continue;
        const UINT8 *root=t->VendorTable;
        if(!root||!eq(root,(const UINT8*)"RSD PTR ",8)||root[15]<2||
           !acpi_valid(root,20)||u32le(root+20)!=36||!acpi_valid(root,36))return;
        const UINT8 *x=(const UINT8*)(UINTN)u64le(root+24);
        if(!x||!eq(x,(const UINT8*)"XSDT",4))return;
        UINT32 n=u32le(x+4);
        if(n<44||(n-36)%8||!acpi_valid(x,n))return;
        for(UINT32 k=36;k<n;k+=8){
            const UINT8 *f=(const UINT8*)(UINTN)u64le(x+k);
            if(!f||!eq(f,(const UINT8*)"FACP",4))continue;
            UINT32 len=u32le(f+4);
            if(len>=129&&acpi_valid(f,len)&&(u32le(f+112)&(1u<<10))&&
               f[116]==1&&f[117]==8&&!f[118]&&f[119]==1&&
               u64le(f+120)==0xb2&&f[128]==0x73)reset_value=f[128];
            return;
        }
    }
}
int lab_can_reboot(void){return reset_value!=0;}
void lab_reboot(void){
    if(!reset_value)return;
    if(nv.stage==20){
        line(8,"Restarting   /   NVMe shutdown");
        reg_set(0x14,reg_get(0x14)|(1u<<14));
        UINT64 t=ticks();
        while((reg_get(0x1c)&12)!=8&&ticks()-t<5*hz)__asm__ volatile("pause");
    }
    line(8,"Restarting   /   ACPI reset");
    __asm__ volatile("outb %0,%w1"::"a"(reset_value),"d"(0xb2):"memory");
    waitms(500);
    line(8,"Reset failed. Power cycle.");
    lab_enabled=0;
    ws_disable();
}

