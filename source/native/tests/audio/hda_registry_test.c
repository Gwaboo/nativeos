// The real discovery and inventory path runs here without PCI or MMIO.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "native.c"

static void check(unsigned slot,unsigned status,const char *reason){
    PciInfo p=hw_pci(slot);
    assert(p.status==status&&p.reason==reason);
    unsigned char text[256]={0};
    Report r={text,0,sizeof text-1};
    hda_pci_line(&r,slot);
    assert(strstr((char*)text,device_pci_status(p.status)));
    if(p.driver)assert(strstr((char*)text,p.driver));
    if(p.reason)assert(strstr((char*)text,p.reason));
}
int main(void){
    const uint32_t ids[]={0xa2f08086,0x26688086,0x293e8086,0x12348086,0xa2f010ec};
    const uint32_t classes[]={0x04030000,0x04030100,0x02000000};
    for(unsigned i=0;i<5;i++)for(unsigned c=0;c<3;c++)for(unsigned rev=0;rev<256;rev++){
        NdPciId k={ids[i],classes[c]|rev};
        assert((nd_choose(pci_adapters,ND_COUNT,k)==ND_HDA+1)==(i<3&&!c));
    }
    NdPciId id={ids[0],classes[0]|7};
    NdPciRule exact={id.id,id.class_rev,~0u};
    NdPciDriver specific=hda_inventory;specific.rules=&exact;specific.rule_count=1;
    NdAdapter list[]={pci_adapters[0],pci_adapters[0],{&specific,"Exact",NULL}};
    assert(nd_choose(list,2,id)==ND_AMBIGUOUS&&nd_choose(list,3,id)==3);
    list[0]=list[2];assert(nd_choose(list,2,id)==1&&nd_choose(list,3,id)==ND_AMBIGUOUS);
    device_count=3;
    devices[0]=(Device){.key=0x80000800,.id=ids[4],.class_rev=classes[0]};
    devices[1]=(Device){.key=0x80001000,.id=ids[0],.class_rev=classes[0]};
    devices[2]=(Device){.key=0x80001800,.id=ids[1],.class_rev=classes[0]};
    audio_probe();
    assert(hd.dev==devices+1&&!hd.regs&&!hd.dma&&!hd.started&&!hd.codec&&!hd.verbs);
    assert(!sound.playing&&!sound.listening);
    unsigned generation=hw_pci(1).generation;
    audio_probe();
    assert(generation&&generation==hw_pci(1).generation);
    assert(hw_pci(0).status==DEVICE_UNBOUND&&!hw_pci(0).driver);
    assert(hw_pci(2).status==DEVICE_UNBOUND&&!hw_pci(2).generation);
    check(1,DEVICE_DETECTED,NULL);
    unsigned char report[512]={0};Report r={report,0,sizeof report-1};
    hardware.pci_incomplete=1;
    hda_inventory_report(&r);
    assert(strstr((char*)report,"Intel HD Audio | Detected")&&
           strstr((char*)report,"Unsupported controller")&&strstr((char*)report,"inventory truncated"));
    assert(!hd.started&&!hd.regs&&!hd.dma&&!hd.verbs);
    ha_state.starting=1;check(1,DEVICE_STARTING,NULL);ha_state.starting=0;
    ha_state.error="No codec found";sound.status="USB audio disconnected";
    check(1,DEVICE_FAILED,ha_state.error);ha_state.error=NULL;
    hd.started=1;check(1,DEVICE_READY,NULL);
    ha_state.draining=1;check(1,DEVICE_DRAINING,NULL);ha_state.draining=0;
    ha_state.stopped=1;check(1,DEVICE_STOPPED,NULL);
    uint8_t profile[HA_PROFILE_BYTES]={
        'N','H','A','2','5','5','v','1',0x86,0x80,0xf0,0xa2,0,0,3,4,
        0x28,0x10,0xa3,7,0x55,2,0xec,0x10,30,20
    };
    assert(ha_profile_valid(profile,sizeof profile)&&!ha_profile_valid(profile,sizeof profile-1));
    for(unsigned i=0;i<sizeof profile;i++){
        profile[i]^=1;assert(!ha_profile_valid(profile,sizeof profile));profile[i]^=1;
    }
    static HDCodec codec;
    codec.id=0x10ec0255;codec.combo=1;codec.ports[0]=1;hd.codec=&codec;
    HDRoute *out=&codec.routes[0][0];out->count=1;out->node[0]=0x14;
    SoundChannel preview={.count=1,.level=85};
    assert(ha_preview_level(&preview)==85);
    ha_profile_set(profile,sizeof profile);
    assert(ha_preview_level(&preview)==30);
    out->node[0]=0x21;assert(ha_preview_level(&preview)==20);
    preview.level=10;assert(ha_preview_level(&preview)==10);preview.level=85;
    out->node[0]=0x1b;assert(ha_preview_level(&preview)==85);out->node[0]=0x21;
    codec.combo=0;assert(ha_preview_level(&preview)==85);codec.combo=1;
    codec.id++;assert(ha_preview_level(&preview)==85);codec.id--;
    hd.dev->id=ids[1];assert(ha_preview_level(&preview)==85);hd.dev->id=ids[0];
    hd.dev->class_rev=classes[1];assert(ha_preview_level(&preview)==85);hd.dev->class_rev=classes[0];
    preview.ports[0].usb=(void *)&preview;assert(ha_preview_level(&preview)==85);preview.ports[0].usb=NULL;
    profile[24]=20;profile[25]=15;ha_profile_set(profile,sizeof profile);
    assert(ha_preview_level(&preview)==15);
    ha_profile_set(NULL,0);assert(ha_preview_level(&preview)==85);
    assert(!hd.dma&&!hd.verbs&&!hd.regs&&!sound.playing&&!sound.listening);
    puts("PASS ALC255 profile caps matching pins only, rejects unknown bytes and never enables hardware");
    puts("PASS 3840 HDA IDs, exact revision priority, ambiguous match rejection and inventory without activation");
    puts("PASS Device Manager and console use one binding, lifecycle, error and truncation state");
}
