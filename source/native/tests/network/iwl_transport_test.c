// MMIO fixture for the 8265 startup protocol. No real PCI accesses.
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "native.c"
int main(void){
    static UINT32 csr[2048];
    static UINT8 dma[4096+IWL_TRANSFER] __attribute__((aligned(4096)));
    static UINT8 bytes[IWL_TRANSFER];
    hz=1000000000;
    wifi.regs=(void *)csr;
    wifi.dma=dma;
    csr[0]=~0u;
    assert(!iwl_claim());
    csr[0]=0x80000;
    for(int i=0;i<2;i++){
        csr[0]&=~0x400000u;
        csr[0x88/4]=0;
        assert(iwl_claim()&&csr[0]==0x480000&&csr[0x88/4]==32);
    }
    csr[0x24/4]=0;
    assert(!iwl_radio_on()&&wifi.blocked);
    csr[0x24/4]=1u<<27;
    assert(iwl_radio_on()&&!wifi.blocked);
    csr[0x24/4]=~0u;
    assert(!iwl_radio_on());
    iwl_queues(0x1000000);
    assert(csr[0x197c/4]==(0x1000000+IWL_KW*4096)/16);
    for(unsigned i=0;i<31;i++){
        unsigned off=i<16?0x19d0+i*4:i<20?0x1bf0+4*(i-16):0x1b20+4*(i-20);
        assert(csr[off/4]==(0x1000000+IWL_TX*4096+i*32768)/256);
    }
    bytes[0]=12;bytes[IWL_TRANSFER-1]=37;
    csr[8/4]=1u<<27;
    assert(iwl_transfer(0,bytes,IWL_TRANSFER));
    assert(!memcmp(bytes,dma+4096,IWL_TRANSFER));
    assert(csr[0x194c/4]==IWL_TRANSFER&&wifi.loaded==IWL_TRANSFER);
    csr[0x450/4]=16;
    assert(iwl_transfer(0x40000,bytes,1024));
    assert(csr[0x44c/4]==16&&csr[0x19c8/4]==0x40000);
    csr[8/4]=1u<<29;
    assert(!iwl_transfer(0x40000,bytes,1024)&&csr[0x44c/4]==16);
    assert(wifi.loaded==IWL_TRANSFER+1024);
    puts("PASS simulated 8265 reclaim, radio switch, queue mapping, firmware staging and bank restoration");
}
