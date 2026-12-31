// Decode simple-bus register windows from the firmware description.
// PCI ranges are a separate address space. Do not treat them as CPU addresses.
#include <libfdt.h>
#include <string.h>
typedef struct {
    uintptr_t mbox,uart,gic,cpu,sd,pm,usb,genet,avs;
    int32_t slope,offset;
    uint32_t uart_irq,sd_irq,usb_irq,genet_irq,phy;
    uint8_t mac[6];
    unsigned cores,workspace;
    char usb_id[16];
    uint64_t ram;
} PiDevices;
static uint64_t cells(const fdt32_t *p,int n){
    return n==2?((uint64_t)fdt32_to_cpu(p[0])<<32)|fdt32_to_cpu(p[1]):fdt32_to_cpu(p[0]);
}
static uintptr_t reg_address(const void *dt,int node,int index){
    if(node<0)return 0;
    int bus=fdt_parent_offset(dt,node),len;
    if(bus<0)return 0;
    int a=fdt_address_cells(dt,bus),s=fdt_size_cells(dt,bus);
    const fdt32_t *r=fdt_getprop(dt,node,"reg",&len);
    if(!r||a<1||a>2||s<1||s>2||len<4*(index+1)*(a+s))return 0;
    r+=index*(a+s);
    uint64_t addr=cells(r,a),bytes=cells(r+a,s);
    if(!bytes||addr+bytes<addr)return 0;
    if(!bus)return addr;
    if(fdt_parent_offset(dt,bus)!=0)return 0;
    int b=fdt_address_cells(dt,0);
    const fdt32_t *p=fdt_getprop(dt,bus,"ranges",&len);
    if(!p||b<1||b>2)return 0;
    if(!len)return addr;
    int stride=a+b+s;
    for(int i=0;i+stride<=len/4;i+=stride){
        uint64_t start=cells(p+i,a),base=cells(p+i+a,b),size=cells(p+i+a+b,s);
        if(addr>=start&&bytes<=size&&addr-start<=size-bytes&&addr-start<=UINT64_MAX-base)
            return base+(addr-start);
    }
    return 0;
}
static unsigned spi(const void *dt,int node){
    if(node<0)return 0;
    int len;
    const fdt32_t *r=fdt_getprop(dt,node,"interrupts",&len);
    return r&&len>=12&&!r[0]&&fdt32_to_cpu(r[1])<988?32+fdt32_to_cpu(r[1]):0;
}
static int pi_discover(const void *dt,PiDevices *d){
    if(!dt||fdt_check_header(dt))return 0;
    if(fdt_node_check_compatible(dt,0,"raspberrypi,4-model-b")||
       fdt_node_check_compatible(dt,0,"brcm,bcm2711"))return 0;
    // A Live boot must never claim a persistent card left in the SD slot.
    int chosen=fdt_path_offset(dt,"/chosen"),length;
    const char *cmd=chosen<0?NULL:fdt_getprop(dt,chosen,"bootargs",&length);
    const char key[]="native.workspace=";
    d->workspace=0;
    while(cmd&&length>1){
        int n=0;
        while(n<length&&cmd[n]&&cmd[n]!=' ')n++;
        if(n>=length)break;
        if(n>=sizeof key-1&&!memcmp(cmd,key,sizeof key-1)){
            const char *v=cmd+sizeof key-1;
            if(d->workspace){d->workspace=0;break;}
            if(n==sizeof key+1&&!memcmp(v,"sd",2))d->workspace=1;
            else if(n==sizeof key+19&&!memcmp(v,"usb-",4)){
                d->workspace=2;
                memcpy(d->usb_id,v+4,16);
                for(unsigned j=0;j<16;j++){
                    char c=d->usb_id[j];
                    if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))d->workspace=0;
                }
                if(!d->workspace)break;
            }else break;
        }
        if(!cmd[n])break;
        cmd+=n+1;length-=n+1;
    }
    int g=fdt_node_offset_by_compatible(dt,-1,"arm,gic-400");
    int u=fdt_node_offset_by_compatible(dt,-1,"arm,pl011");
    int sd=fdt_path_offset(dt,"mmc0");
    d->uart=reg_address(dt,u,0);d->uart_irq=spi(dt,u);
    d->mbox=reg_address(dt,fdt_node_offset_by_compatible(dt,-1,"brcm,bcm2835-mbox"),0);
    d->gic=reg_address(dt,g,0);d->cpu=reg_address(dt,g,1);
    d->sd=reg_address(dt,sd,0);d->sd_irq=spi(dt,sd);
    d->pm=reg_address(dt,fdt_node_offset_by_compatible(dt,-1,"brcm,bcm2835-pm-wdt"),0);
    int thermal=fdt_node_offset_by_compatible(dt,-1,"brcm,bcm2711-thermal");
    int zone=fdt_path_offset(dt,"/thermal-zones/cpu-thermal"),size;
    if(thermal>=0&&zone>=0){
        const char *status=fdt_getprop(dt,thermal,"status",&size);
        if(!status||(size==5&&!memcmp(status,"okay",5))){
            const fdt32_t *coeff=fdt_getprop(dt,zone,"coefficients",&size);
            if(coeff&&size==8){
                d->avs=reg_address(dt,fdt_parent_offset(dt,thermal),0);
                d->slope=fdt32_to_cpu(coeff[0]);d->offset=fdt32_to_cpu(coeff[1]);
            }
        }
    }
    int nic=fdt_node_offset_by_compatible(dt,-1,"brcm,bcm2711-genet-v5");
    if(nic>=0){
        int n;
        const char *status=fdt_getprop(dt,nic,"status",&n);
        if(!status||(n==5&&!memcmp(status,"okay",5))){
            const fdt32_t *ref=fdt_getprop(dt,nic,"phy-handle",&n);
            int phy=ref&&n==4?fdt_node_offset_by_phandle(dt,fdt32_to_cpu(*ref)):-1;
            const fdt32_t *reg=phy>=0?fdt_getprop(dt,phy,"reg",&n):NULL;
            d->phy=reg&&n==4?fdt32_to_cpu(*reg):32;
            d->genet=reg_address(dt,nic,0);d->genet_irq=spi(dt,nic);
            const void *mac=fdt_getprop(dt,nic,"local-mac-address",&n);
            if(!mac)mac=fdt_getprop(dt,nic,"mac-address",&n);
            if(mac&&n==6)memcpy(d->mac,mac,6);
        }
    }
    int usb=fdt_node_offset_by_compatible(dt,-1,"brcm,bcm2835-usb");
    if(usb<0)usb=fdt_node_offset_by_compatible(dt,-1,"brcm,bcm2708-usb");
    if(usb>=0){
        int n;
        const char *status=fdt_getprop(dt,usb,"status",&n);
        if(!status||(n==5&&!memcmp(status,"okay",5))){
            d->usb=reg_address(dt,usb,0);d->usb_irq=spi(dt,usb);
        }
    }
    int a=fdt_address_cells(dt,0),s=fdt_size_cells(dt,0),node,len;
    int cpus=fdt_path_offset(dt,"/cpus");
    if(cpus>=0)fdt_for_each_subnode(node,dt,cpus){
        const char *kind=fdt_getprop(dt,node,"device_type",&len);
        if(!kind||len!=4||memcmp(kind,"cpu",4))continue;
        const char *status=fdt_getprop(dt,node,"status",&len);
        if(!status||(len==5&&!memcmp(status,"okay",5)))d->cores++;
    }
    if(!d->cores)d->cores=1;
    if(a==2&&(s==1||s==2)){
        fdt_for_each_subnode(node,dt,0){
            const char *kind=fdt_getprop(dt,node,"device_type",&len);
            if(!kind||len!=7||memcmp(kind,"memory",7))continue;
            const fdt32_t *p=fdt_getprop(dt,node,"reg",&len);
            for(int j=0;p&&j+a+s<=len/4;j+=a+s)d->ram+=cells(p+j+a,s);
        }
    }
    return 1;
}
