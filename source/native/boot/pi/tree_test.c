#include <stdio.h>
#include <assert.h>
#include "tree.h"
int main(int argc,char **argv){
    assert(argc==2);
    static unsigned char blob[256*1024] __attribute__((aligned(8)));
    PiDevices d={0};
    FILE *f=fopen(argv[1],"rb");assert(f);
    size_t n=fread(blob,1,sizeof blob,f);fclose(f);
    assert(n>=40&&n==fdt_totalsize(blob));
    assert(pi_discover(blob,&d)&&d.cores==4);
    assert(d.avs==0xfd5d2000&&d.slope==-487&&d.offset==410040);
    assert(d.genet==0xfd580000&&d.genet_irq==189&&d.phy==1);
    assert(d.uart==0xfe201000&&d.uart_irq==153);
    assert(d.sd==0xfe340000&&d.sd_irq==158);
    assert(d.gic==0xff841000&&d.cpu==d.gic+4096);
    assert(d.mbox==0xfe00b880&&d.pm==0xfe100000);
    assert(!d.workspace);
    assert(!fdt_open_into(blob,blob,sizeof blob));
    int node=fdt_path_offset(blob,"/chosen");
    if(node<0)node=fdt_add_subnode(blob,0,"chosen");
    assert(node>=0);
    const char *args[]={"console=tty native.workspace=sd quiet","native.workspace=ram",
        "native.workspace=sdx","other=native.workspace=sd","native.workspace=sd native.workspace=ram",
        "native.workspace=ram native.workspace=sd","native.workspace=sd native.workspace=sd",""};
    for(unsigned i=0;i<sizeof args/sizeof *args;i++){
        assert(!fdt_setprop_string(blob,node,"bootargs",args[i]));
        d=(PiDevices){0};
        assert(pi_discover(blob,&d)&&d.workspace==(i==0));
    }
    assert(!fdt_setprop_string(blob,node,"bootargs","native.workspace=usb-0123456789abcdef"));
    d=(PiDevices){0};
    assert(pi_discover(blob,&d)&&d.workspace==2&&!memcmp(d.usb_id,"0123456789abcdef",16));
    puts("PASS explicit SD opt-in and ambiguous workspace options");
    int sd=fdt_path_offset(blob,"mmc0");
    assert(sd>=0);
    assert(!fdt_setprop_string(blob,sd,"status","disabled"));
    d=(PiDevices){0};
    assert(pi_discover(blob,&d)&&!d.sd&&!d.sd_irq);
    assert(!fdt_setprop_string(blob,sd,"status","okay"));
    assert(!fdt_setprop_string(blob,sd,"compatible","unsupported,mmc"));
    d=(PiDevices){0};
    assert(pi_discover(blob,&d)&&!d.sd&&!d.sd_irq);
    puts("PASS disabled and unsupported SD controllers skipped");
    assert(!pi_discover(NULL,&d));
    puts("PASS Pi 4 device tree, bus ranges, PHY and IRQs");
}
