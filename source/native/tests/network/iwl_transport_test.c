// MMIO fixture for the 8265 startup protocol. No real PCI accesses.
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "native.c"
int main(void){
    static UINT32 csr[2048];
    static UINT8 dma[4096*IWL_DMA_PAGES] __attribute__((aligned(4096)));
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
    // Script one short NVM reply. Header, opcode, target and lengths
    // must match the read-only request. No NVM write path exists.
    csr[8/4]=0;
    csr[0x450/4]=0x806000;
    assert(!iwl_scheduler(0x807000));
    assert(iwl_scheduler(0x806000));
    UINT8 *reply=dma+4096*IWL_RX;
    reply[0]=76;reply[4]=0x88;reply[10]=64;reply[12]=1;reply[13]=0x5a;reply[16]=42;
    dma[1024]=1;
    assert(iwl_nvm(1,4)==reply+16&&wifi.replies==1&&wifi.bytes==64&&wifi.section==1);
    const UINT8 expected[]={0x88,0,0,0,0,0,1,0,0,0,0,8};
    assert(!memcmp(dma+2048,expected,sizeof expected));
    assert(dma[IWL_TX*4096+3]==1&&dma[IWL_TX*4096+8]==192);
    memcpy(reply+4096,reply,20);
    reply[4096+6]=1;reply[4096+14]=1;
    dma[1024]=2;
    assert(!iwl_nvm(1,4)&&wifi.replies==1&&wifi.nvm_status==1);
    memcpy(reply+8192,reply,20);
    reply[8192+6]=2;reply[8192]=12;
    dma[1024]=3;
    assert(!iwl_nvm(1,4)&&wifi.replies==1);
    assert(!iwl_nvm(1,4)&&wifi.commands==3);
    puts("PASS read-only 8265 command descriptors, rejection, truncation and queue limit");
    puts("PASS simulated 8265 reclaim, radio switch, queue mapping, firmware staging and bank restoration");
}
