// One binding record per PCI function, allocated only while a driver is
// installed. Callbacks are synchronous ring-0 calls; there is no host DMA
// transport, interrupt queue or watchdog state.
#ifndef NATIVE_MODULE_TRANSPORT_H
#define NATIVE_MODULE_TRANSPORT_H
typedef struct {
    ModuleImage image;
    Device *device;
    unsigned index,attached,command;
} Module;
_Static_assert(sizeof(Module)<=4096,"driver control page");
_Static_assert(MAX_DEVICES<=UINT8_MAX,"PCI owner index");
static struct {
    Module *slot[MAX_DEVICES];
    uint8_t owner[MAX_DEVICES];
    unsigned count,generation,locked;
} modules;
#include "pci.h"
#endif
