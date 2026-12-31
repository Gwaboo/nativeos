// Synthetic MP configuration, no PCI ports or physical MMIO.
#include <assert.h>
#include <stdio.h>
#include <efi.h>
#include <efilib.h>
#include "network/wire.h"
#include "filesystem/volume.h"
#include "platform/acpi.h"
#include "platform/pci_pin.h"

int main(void){
    UINT8 t[76]={[4]=68,[34]=3,
        [44]=1,2,'P','C','I',' ',' ',' ',
        [52]=2,3,0x20,1,0,0,0xc0,0xfe,
        [60]=3,0,15,0,2,13,3,17,
        [68]=3,0,15,0,2,14,3,17};
    unsigned input=0,key=0x80021800;
    assert(pin_target(t,key,2,&input)==0xfec00000&&input==17);
    assert(!pin_target(t,key,0,&input)&&!pin_target(t,key,1,&input));
    assert(!pin_target(t,key+65536,2,&input));
    t[4]=76;t[34]=4;
    assert(!pin_target(t,key,2,&input)); // shared
    t[75]=18;
    assert(pin_target(t,key,2,&input)==0xfec00000);
    t[62]=5;assert(!pin_target(t,key,2,&input)); // active high, edge-triggered
    t[62]=0;t[55]=0;assert(!pin_target(t,key,2,&input));
    t[55]=1;t[34]=3;assert(!pin_target(t,key,2,&input));
    t[34]=4;t[4]=75;assert(!pin_target(t,key,2,&input));
    puts("PASS INTx direct PCI pin, missing, shared, incompatible and truncated routes");
}
