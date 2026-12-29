// Full Native checkout only. audio_probe reads the cached PCI table.
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "native.c"
#include "hda_rules.h"

int main(void){
    const uint32_t ids[]={0xa2f08086,0x26688086,0x293e8086,0x12348086,0xa2f010ec};
    const uint32_t classes[]={0x04030000,0x04030100,0x02000000};
    unsigned checked=0;
    for(unsigned i=0;i<sizeof ids/sizeof ids[0];i++)
    for(unsigned j=0;j<sizeof classes/sizeof classes[0];j++)
    for(unsigned rev=0;rev<256;rev++){
        device_count=1;
        hd.dev=NULL;
        devices[0]=(Device){.id=ids[i],.class_rev=classes[j]|rev};
        audio_probe();
        NdPciId k={devices[0].id,devices[0].class_rev};
        assert(nd_matches(&hda_inventory,k)==(hd.dev!=NULL));
        checked++;
    }
    device_count=3;
    devices[0]=(Device){.id=ids[3],.class_rev=classes[0]};
    devices[1]=(Device){.id=ids[0],.class_rev=classes[0]};
    devices[2]=(Device){.id=ids[1],.class_rev=classes[0]};
    hd.dev=NULL;
    audio_probe();
    unsigned selected=0;
    for(;selected<device_count;selected++){
        NdPciId key={devices[selected].id,devices[selected].class_rev};
        if(nd_matches(&hda_inventory,key))break;
    }
    assert(selected==1 && hd.dev==devices+selected && !hd.started && !hd.dma);
    printf("PASS HDA parity with audio_probe on %u PCI combinations and first-match order\n",checked);
}
