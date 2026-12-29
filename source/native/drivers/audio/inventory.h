// The monitor, desktop and console observe this binding. A match does
// not map a BAR, issue a codec verb, allocate DMA or enable a stream.
#include "drivers/registry.h"
#include "design/hda_rules.h"
enum { ND_HDA };
static NdAdapter pci_adapters[]={
    [ND_HDA]={&hda_inventory,"Intel HD Audio",NULL}
};
enum { ND_COUNT=sizeof pci_adapters/sizeof *pci_adapters };
_Static_assert((unsigned)ND_COUNT<ND_AMBIGUOUS,"driver index width");
static struct {unsigned starting,draining,stopped;const char *error;} ha_state;
static void audio_probe(void){
    if(hd.dev||hd.started||ha_state.starting||audio_closing)return;
    nd_enumerate(pci_adapters,ND_COUNT);
    hd.dev=pci_adapters[ND_HDA].selected;
    if(hd.dev)sound.status="HD Audio detected";
}
