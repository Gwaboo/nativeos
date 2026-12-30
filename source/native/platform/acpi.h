// One motherboard table walk, before the final memory map. Consumers
// read the snapshot rather than walking the XSDT from each driver.
static unsigned has_wdat;
static const UINT8 *boot_fadt,*boot_iommu;
static int boot_acpi;
static int acpi_valid(const UINT8 *b,UINT32 n){
    if(!b||n<20||n>1024*1024)return 0;
    UINT8 sum=0;
    for(UINT32 i=0;i<n;i++)sum+=b[i];
    return sum==0;
}
static void acpi_scan(EFI_SYSTEM_TABLE *sys){
    boot_fadt=boot_iommu=NULL;
    boot_acpi=has_wdat=0;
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
        if(boot_acpi){boot_acpi=-1;return;}
        boot_acpi=1;
        for(UINT32 k=36;k<n;k+=8){
            const UINT8 *f=(const UINT8*)(UINTN)u64le(x+k);
            if(f&&(eq(f,(const UINT8*)"DMAR",4)||eq(f,(const UINT8*)"IVRS",4))){
                if(boot_iommu)boot_acpi=-1;
                boot_iommu=f;
            }
            if(f&&eq(f,(const UINT8*)"WDAT",4)&&acpi_valid(f,u32le(f+4)))has_wdat=1;
            if(!f||!eq(f,(const UINT8*)"FACP",4))continue;
            UINT32 len=u32le(f+4);
            if(len<116||!acpi_valid(f,len))continue;
            boot_fadt=f;
        }
    }
}
