// Read ACPI before the boot-services handoff. Only enable the exact
// byte-wide I/O reset mechanism verified on this OptiPlex.
extern void ws_disable(void);
static unsigned has_wdat;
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
            if(f&&eq(f,(const UINT8*)"WDAT",4)&&acpi_valid(f,u32le(f+4)))has_wdat=1;
            if(!f||!eq(f,(const UINT8*)"FACP",4))continue;
            UINT32 len=u32le(f+4);
            if(len>=129&&acpi_valid(f,len)&&(u32le(f+112)&(1u<<10))&&
               f[116]==1&&f[117]==8&&!f[118]&&f[119]==1&&
               u64le(f+120)==0xb2&&f[128]==0x73)reset_value=f[128];
        }
    }
}
int lab_can_reboot(void){return reset_value!=0;}
// The first accepted request owns the transition until cancellation or
// hardware handoff. Admission alone never touches a controller.
static unsigned power_pending,power_active;
static UINT64 power_deadline;
static int power_request(unsigned request){
    if(power_pending||!request||request>2)return 0;
    if(request==1?!lab_can_reboot():(!RT||!RT->ResetSystem))return 0;
    power_deadline=ticks()+10*hz;
    power_pending=request;
    return 1;
}
void lab_reboot(void){power_request(1);}
void lab_poweroff(void){power_request(2);}

// After shutdown notification the controller must never accept more I/O.
// A missing controller or an unconfirmed shutdown is a terminal error.
static int power_storage(void){
    if(nv.stage!=20)return 1;
    UINT32 cc=reg_get(0x14);
    if(cc==~0u||!(cc&1)||(cc&(3u<<14)))return 0;
    reg_set(0x14,cc|(1u<<14));
    return io_register((void *)(UINTN)(nv.mmio+0x1c),4,14,8,5*hz,ticks_ms(1));
}
#ifdef NATIVE_VM_TEST
// VM tests stop at the actual controller acknowledgement, before reset.
static unsigned vm_handoffs;
static void power_handoff(void){
    // Model a platform that takes time to react, even when QEMU retires
    // every controller immediately. This never invokes firmware or ACPI.
    io_delay(ticks_ms(2));
    vm_handoffs++;
}
#else
static void power_handoff(void){
    if(power_pending==2){
        note("Powering off");
        firmware_enter();
        RT->ResetSystem(EfiResetShutdown,EFI_SUCCESS,0,NULL);
        firmware_leave();
    }else{
        note("Restarting   /   ACPI reset");
        __asm__ volatile("outb %0,%w1"::"a"(reset_value),"d"(0xb2):"memory");
        io_delay(ticks_ms(500));
    }
    note("Reset failed. Power cycle.");
}
#endif
