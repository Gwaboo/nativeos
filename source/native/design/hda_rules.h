// Draft metadata for parity testing against drivers/audio/hda.h::audio_probe.
// Replace the old predicate during migration. Do not ship two copies.
#ifndef NATIVE_DESIGN_HDA_H
#define NATIVE_DESIGN_HDA_H
#include "driver.h"
static const NdPciRule hda_rules[]={
    {0xa2f08086,0x04030000,0xffffff00},
    {0x26688086,0x04030000,0xffffff00},
    {0x293e8086,0x04030000,0xffffff00}
};
// Deliberately inventory only. With no control function activation is forbidden.
static const NdPciDriver hda_inventory={
    sizeof(NdPciDriver),ND_REVISION,"native.audio.intel-hda",
    hda_rules,sizeof hda_rules/sizeof hda_rules[0],0,0
};
#endif
