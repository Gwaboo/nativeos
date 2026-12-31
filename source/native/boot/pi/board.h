#pragma once
#include "platform/types.h"
#include "platform/pci_device.h"
#include "../../../display/frame.h"
typedef struct {
    Display display;
    uint64_t ram;
    unsigned cores,workspace;
    const char *usb_id;
} PiBoard;
typedef struct {
    const char *name,*driver;
    uintptr_t base;
    unsigned cls,irq,id;
} PiDevice;
typedef struct {unsigned vendor,product,role,speed,interval;} PiHid;
extern PiHid pi_hid;
extern PiDevice pi_device[16];
unsigned pi_temperature(void);
extern unsigned pi_count,pi_controller;
void pi_desktop(const PiBoard *);
void pi_key(unsigned,unsigned);
void pi_keys(const unsigned char report[8]);
void pi_pointer(int,int,int,int);
void pi_network(unsigned phase,uint32_t ip,unsigned mbps);
void pi_log(const char *);
int pi_sd_start(void);
int pi_blocks(int,uint32_t,unsigned,uint8_t *);
typedef struct {
    uintptr_t cfg,mmio;
    unsigned irq,index;
    Device endpoint;
} PiHost;
extern PiHost pi_host;
int pi_intx(int on);
void pi_xirq(void);
void pi_hid_changed(void);
uint64_t pi_io_deadline(void);
enum { IO_BASE=60u<<20,IO_PAGES=1024 };
uint64_t pi_ms(void);
void pi_events(void);
uint64_t pi_wait(void);
uint64_t pi_ticks(void);
extern uint64_t hz;
const char *pi_power(int);
