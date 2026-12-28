#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "drivers/usb/config.h"
#include "drivers/usb/hid.h"

static void interfaces(void){
    uint8_t d[]={9,2,59,0,2,1,0,128,50,
        9,4,0,0,1,3,1,1,0, 9,33,17,1,0,1,34,63,0, 7,5,129,3,8,0,4,
        9,4,1,0,1,3,0,0,0, 9,33,17,1,0,1,34,123,0, 7,5,130,3,64,0,1};
    UsbConfig c;
    assert(usb_config(&c,d,sizeof d,3,0));
    assert(c.keyboard.in==3&&c.keyboard.interval==3);
    assert(c.count==1&&c.pointer[0].in==5&&c.pointer[0].bytes==64);
    assert(!c.pointer[0].interval&&c.pointer[0].descriptor==123);
    unsigned exp;
    for(unsigned i=1;i<=4;i++)assert(usb_interval(3,i,&exp)&&exp==i-1);
    assert(usb_interval(1,1,&exp)&&exp==3);
    assert(usb_interval(2,10,&exp)&&exp==6);
    assert(!usb_interval(3,0,&exp)&&!usb_interval(3,17,&exp));
    d[58]=0;assert(!usb_config(&c,d,sizeof d,3,0));d[58]=1;
    d[52]=8;assert(!usb_config(&c,d,sizeof d,3,0));
    d[52]=7;d[17]=0;d[37]=1;
    assert(usb_config(&c,d,sizeof d,3,0)&&c.keyboard.in&&!c.count);
}
static void standard(void){
    uint8_t d[]={0x05,1,0x09,2,0xa1,1,0x05,9,0x19,1,0x29,3,0x75,1,0x95,3,0x81,2,
        0x75,5,0x95,1,0x81,1,0x05,1,0x09,0x30,0x09,0x31,0x09,0x38,0x75,8,0x95,3,0x81,6,0xc0};
    HidLayout l;
    assert(hid_parse(&l,d,sizeof d,4)&&l.bytes==4);
    HidMotion m={0};
    assert(hid_decode(&l,(uint8_t[]){5,128,127,255},4,&m));
    assert(m.buttons==5&&m.x==-128&&m.y==127&&m.wheel==-1);
    assert(!hid_parse(&l,d,sizeof d,3));
    for(unsigned i=0;i<sizeof d;i++)assert(!hid_parse(&l,d,i,8));
    d[37]=2;assert(!hid_parse(&l,d,sizeof d,8));d[37]=6;
    uint8_t numbered[sizeof d+2]={0x85,3};
    memcpy(numbered+2,d,sizeof d);
    assert(hid_parse(&l,numbered,sizeof numbered,5)&&l.report[0].id==3);
    assert(!hid_parse(&l,numbered,sizeof numbered,4));
}
static void gaming(void){
    // Separate button and motion IDs, a vendor prefix, reversed axes,
    // independent feature bits, a 16-bit wheel and a 12-byte input packet.
    uint8_t d[]={5,1,9,2,0xa1,1,0x85,1,5,9,0x19,1,0x29,16,0x75,1,0x95,16,0x81,2,
        0x85,7,0x75,8,0x95,5,0x81,1,0xb1,2,0xa4,5,1,9,0x31,9,0x30,9,0x38,
        0x75,16,0x95,3,0x81,6,0xb4,0xc0};
    HidLayout l;
    assert(hid_parse(&l,d,sizeof d,64)&&l.bytes==12&&l.count==2);
    HidMotion m={0};
    uint8_t p[]={7,0,0,0,0,0,0,128,0xff,0x7f,0xfe,0xff};
    assert(hid_decode(&l,(uint8_t[]){1,24,128},3,&m)&&m.buttons==0x8018);
    for(unsigned i=0;i<sizeof p;i++)assert(!hid_decode(&l,p,i,&m));
    assert(hid_decode(&l,p,sizeof p,&m)&&m.buttons==0x8018);
    assert(m.x==32767&&m.y==-32768&&m.wheel==-2);
    p[0]=9;assert(!hid_decode(&l,p,sizeof p,&m));
    assert(hid_decode(&l,(uint8_t[]){1,0,0},3,&m)&&!m.buttons&&!m.x&&!m.y&&!m.wheel);
    assert(!hid_parse(&l,d,sizeof d,8));
    uint8_t packed[]={5,1,9,2,0xa1,1,9,48,9,49,0x75,12,0x95,2,0x81,6,0xc0};
    assert(hid_parse(&l,packed,sizeof packed,3));
    assert(hid_decode(&l,(uint8_t[]){0,0xf8,0x7f},3,&m)&&m.x==-2048&&m.y==2047);
    assert(!hid_parse(&l,(uint8_t[]){0xb4},1,8));
    assert(!hid_parse(&l,(uint8_t[]){0x75,32,0x97,255,255,255,255,0x81,2},9,8));
}
int main(void){
    interfaces();standard();gaming();
    puts("PASS USB interfaces, intervals, report IDs, packed axes, 16 buttons, wheel and invalid descriptors");
}
