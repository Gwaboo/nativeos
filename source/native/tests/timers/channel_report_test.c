// The local and SSH DMA commands share the same foreground snapshot.
// No controller, register mapping or task scheduler is required to read it.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/dma.h"
#include "services/reports/format.h"
enum { USB_AUDIO=1,MAX_DEVICES=128 };
typedef struct { EngineChannel channel; } Endpoint;
typedef struct { unsigned cls;Endpoint ep0,rx,tx; } XSlot;
typedef struct { Endpoint command;unsigned used;XSlot *slots_used[2]; } XHost;
static struct { EngineChannel lease; } nv_io,nv_peer;
static EngineChannel rtl_rx,rtl_tx,iwl_rx,iwl_tx,iwl_request,iwl_pages;
static struct { EngineChannel channel[2]; } hd;
static struct { EngineChannel flip; } gpu;
static XHost xhosts[1];
static unsigned xhost_count;
#include "services/reports/channels.h"

typedef struct { uintptr_t grant; } Device;
typedef struct {
    struct { Device *dev;volatile uint32_t *page; } port;
    EngineChannel channel;
    unsigned quarantined;
} Module;
static struct { Module *slot[MAX_DEVICES];unsigned count; } modules;
static unsigned grants;
static const char *vtd_status(void){return grants?"enabled":"unavailable";}
static int vtd_owned(const Device *d,uintptr_t base){
    assert(d&&base);
    return grants&&d->grant==base;
}
#include "services/reports/modules.h"

static char buffer[1024];
static void snapshot(const char *storage){
    Report r={(unsigned char *)buffer,0,sizeof buffer};
    channel_report(&r,storage);
    assert(r.n<sizeof buffer);
    buffer[r.n]=0;
}
int main(void){
    snapshot("SATA (AHCI)");
    assert(strstr(buffer,"  SATA (AHCI)  0 / 0\r\n")&&!strstr(buffer,"NVMe"));
    assert(strstr(buffer,"  Loadable  0 / 0\r\n"));
    assert(strstr(buffer,"Drivers 0 | DMA bindings 0 | isolated 0 | quarantined 0\r\n"));
    assert(strstr(buffer,"VT-d | unavailable\r\n"));
    assert(channel_begin(&rtl_rx,0));
    XSlot audio={.cls=USB_AUDIO};
    xhost_count=1;xhosts[0].used=2;xhosts[0].slots_used[1]=&audio;
    assert(channel_begin(&audio.tx.channel,0));
    Device first={0x2000},last={0x3000};
    Module sensor={0},a={.port={&first,(void *)0x2000}},b={.port={&last,(void *)0x3000}};
    modules.slot[1]=&sensor;modules.slot[65]=&a;modules.slot[MAX_DEVICES-1]=&b;
    modules.count=3;
    unsigned ticket=channel_begin(&a.channel,100);
    assert(ticket&&channel_begin(&b.channel,200)&&channel_cancel(&b.channel,b.channel.generation));
    b.quarantined=1;
    grants=1;last.grant=0x4000;
    snapshot("NVMe");
    assert(strstr(buffer,"  NVMe  0 / 0\r\n"));
    assert(strstr(buffer,"  Ethernet  1 / 0\r\n")&&strstr(buffer,"  USB ISO  1 / 0\r\n"));
    assert(strstr(buffer,"  Loadable  1 / 1\r\n"));
    assert(strstr(buffer,"Drivers 3 | DMA bindings 2 | isolated 1 | quarantined 1\r\n"));
    assert(strstr(buffer,"VT-d | enabled\r\n"));
    assert(channel_retire(&a.channel,ticket)&&channel_draining(&b.channel));
    last.grant=0x3000;
    snapshot("NVMe");
    assert(strstr(buffer,"  Loadable  0 / 1\r\n"));
    assert(strstr(buffer,"Drivers 3 | DMA bindings 2 | isolated 2 | quarantined 1\r\n"));
    // A short client buffer must receive a prefix without touching its tail.
    unsigned char dst[sizeof buffer];
    for(unsigned i=0;i<=strlen(buffer);i++){
        Report r={dst,0,i};
        dst[i]=0xaa;
        channel_report(&r,"NVMe");
        assert(r.n==i&&!memcmp(dst,buffer,i)&&dst[i]==0xaa);
    }
    puts("PASS DMA report, sparse driver bindings, drain, quarantine, VT-d grants and short buffers");
}
