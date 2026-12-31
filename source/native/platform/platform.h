// Snapshot SMBIOS while the firmware owns its tables. No serial numbers.
#include "inventory.h"
static unsigned cooling_count,fan_nominal,probe_count;
static void smbios_name(const UINT8 *p,const UINT8 *end,unsigned idx,char *out,unsigned cap){
    if(!idx)return;
    while(p<end&&--idx){
        while(p<end&&*p)p++;
        if(p<end)p++;
    }
    while(p<end&&*p&&cap>1){*out++=(*p>=32&&*p<127)?*p:'?';p++;cap--;}
    *out=0;
}
static void platform_prepare(EFI_SYSTEM_TABLE *sys){
    acpi_scan(sys);
    pin_inventory(sys);
    reset_prepare();
    if(cpu_leaf(0x80000000,0).a>=0x80000004)cpu_brand((uint8_t*)hardware.processor);
    EFI_GUID ids[]={SMBIOS3_TABLE_GUID,SMBIOS_TABLE_GUID};
    for(unsigned j=0;j<2;j++)for(UINTN i=0;i<sys->NumberOfTableEntries;i++){
        EFI_CONFIGURATION_TABLE *t=sys->ConfigurationTable+i;
        if(!eq((UINT8 *)&t->VendorGuid,(UINT8 *)&ids[j],16))continue;
        const UINT8 *e=t->VendorTable;
        if(!e)continue;
        if(!j&&(!eq(e,(const UINT8*)"_SM3_",5)||e[6]!=24||!acpi_valid(e,24)))continue;
        if(j&&(!eq(e,(const UINT8*)"_SM_",4)||e[5]!=31||!acpi_valid(e,31)))continue;
        UINTN addr=j?u32le(e+24):u64le(e+16),n=j?u16le(e+22):u32le(e+12);
        if(!addr||!n||n>0x100000||addr>0x7fffffffffffULL-n)continue;
        const UINT8 *p=(void *)addr,*end=p+n;
        while(end-p>=6&&p[0]!=127&&p[1]>=4&&p[1]<=end-p-2){
            const UINT8 *a=p+p[1],*z=a;
            while(end-z>=2&&(z[0]||z[1]))z++;
            if(end-z<2)break;
            if(p[0]==1&&p[1]>=6){
                smbios_name(a,z,p[4],manufacturer,sizeof manufacturer);
                smbios_name(a,z,p[5],model_name,sizeof model_name);
            }
            if(p[0]==17){
                MemoryModule *m=memory_record(p,p[1]);
                if(m&&p[1]>=17)smbios_name(a,z,p[16],m->slot,sizeof m->slot);
            }
            if(p[0]==27&&p[1]>=14){
                cooling_count++;
                if((p[6]&31)==3&&u16le(p+12)!=0x8000)fan_nominal=u16le(p+12);
            }
            if(p[0]==28)probe_count++;
            p=z+2;
        }
        return;
    }
}
static volatile UINT8 *device_mapping(Device *d,unsigned bar_index,UINT64 bytes,int enable){
    UINT64 a=pci_base(d,bar_index);
    if(a<0x100000||a>=0x7fff00000000ULL||!d->assigned||bytes>d->length[bar_index]||
       pci_read(d->key,0)!=d->id||
       !cache_mmio(a,d->length[bar_index]))return NULL;
    UINT16 cmd=pci_read(d->key,4);
    if(!(cmd&2)){
        // Drivers may enable register decode on their own assigned BARs.
        // Passive inventory never changes PCI command bits.
        if(!enable||!policy.root)return NULL;
        pci_write16(d->key,4,cmd|2);
        if(!(pci_read(d->key,4)&2))return NULL;
    }
    return (volatile UINT8 *)(UINTN)a;
}
static volatile UINT8 *mapped(Device *d,unsigned bar_index,UINT64 bytes){
    return device_mapping(d,bar_index,bytes,0);
}
static inline UINT32 mm32(volatile UINT8 *p,unsigned off){return *(volatile UINT32 *)(p+off);}
static inline UINT16 io16(UINT16 port){
    UINT16 x;
    __asm__ volatile("inw %w1,%w0":"=a"(x):"d"(port):"memory");
    return x;
}
