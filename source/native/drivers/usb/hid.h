// Native HID input plans. Only the attach path interprets descriptors.
#ifndef NATIVE_HID_H
#define NATIVE_HID_H
#include <stdint.h>
enum { HID_IDS=8,HID_BUTTONS=16,HID_MAX_DESCRIPTOR=2048,HID_PACKET=1024 };
typedef struct { uint16_t bit;uint8_t width; } HidAxis;
typedef struct {
    uint16_t bits,buttons,button_bit[HID_BUTTONS];
    uint8_t id;
    HidAxis x,y,wheel;
} HidReport;
typedef struct {
    HidReport report[HID_IDS];
    unsigned count,bytes;
} HidLayout;
typedef struct { int x,y,wheel;unsigned buttons; } HidMotion;
typedef struct { unsigned page,size,count,id; } HidGlobals;
typedef struct { unsigned usage[32],used,first,last; } HidLocal;

static unsigned hid_usage(const HidLocal *l,unsigned i){
    if(i<l->used)return l->usage[i];
    i-=l->used;
    return l->first&&l->last>=l->first&&i<=l->last-l->first?l->first+i:0;
}
static HidReport *hid_id(HidLayout *layout,unsigned id){
    for(unsigned i=0;i<layout->count;i++)if(layout->report[i].id==id)return layout->report+i;
    if(layout->count==HID_IDS)return 0;
    HidReport *r=layout->report+layout->count++;
    r->id=id;return r;
}
// Account for all Input bits, including constants and unrelated collections.
// Output and Feature reports have their own independent offsets.
static int hid_input(HidLayout *layout,HidGlobals g,const HidLocal *l,unsigned flags,int mouse){
    if(!g.size||!g.count||g.size>HID_PACKET*8||g.count>HID_PACKET*8/g.size)return 0;
    HidReport *r=hid_id(layout,g.id);
    if(!r)return 0;
    unsigned bit=r->bits,end=bit+g.size*g.count;
    if(end>HID_PACKET*8)return 0;
    r->bits=end;
    unsigned bytes=(end+7)/8+!!g.id;
    if(bytes>layout->bytes)layout->bytes=bytes;
    if(!mouse||(flags&3)!=2)return 1;
    for(unsigned i=0;i<g.count&&i<64;i++,bit+=g.size){
        unsigned u=hid_usage(l,i);
        if(u>0x90000&&u<=0x90000+HID_BUTTONS&&g.size==1){
            unsigned j=u-0x90001;
            r->buttons|=1u<<j;r->button_bit[j]=bit;
        }
        if(!(flags&4)||g.size<2||g.size>16)continue;
        HidAxis *a=u==0x10030?&r->x:u==0x10031?&r->y:u==0x10038?&r->wheel:0;
        if(a)*a=(HidAxis){bit,g.size};
    }
    return 1;
}
static int hid_parse(HidLayout *layout,const uint8_t *d,unsigned len,unsigned packet){
    *layout=(HidLayout){0};
    if(!len||len>HID_MAX_DESCRIPTOR||!packet||packet>HID_PACKET)return 0;
    HidGlobals g={0},stack[4];
    HidLocal local={0};
    unsigned depth=0,sp=0,mouse=0,numbered=0,plain=0;
    for(unsigned pos=0;pos<len;){
        unsigned tag=d[pos++],n=tag&3,v=0;
        if(n==3)n=4;
        if(tag==254||n>len-pos)return 0;
        for(unsigned j=0;j<n;j++)v|=(unsigned)d[pos++]<<(8*j);
        unsigned usage=n==4?v:(g.page<<16)|v;
        switch(tag&252){
        case 0x04:if(v>65535)return 0;g.page=v;break;
        case 0x74:g.size=v;break;
        case 0x94:g.count=v;break;
        case 0x84:if(!v||v>255)return 0;g.id=v;break;
        case 0xa4:if(sp==4)return 0;stack[sp++]=g;break;
        case 0xb4:if(!sp)return 0;g=stack[--sp];break;
        case 0x08:if(local.used<32)local.usage[local.used++]=usage;break;
        case 0x18:local.first=usage;break;
        case 0x28:local.last=usage;break;
        case 0xa0:
            if(++depth>32)return 0;
            if(!mouse&&v==1&&hid_usage(&local,0)==0x10002)mouse=depth;
            break;
        case 0xc0:
            if(!depth)return 0;
            if(mouse==depth)mouse=0;
            depth--;break;
        case 0x80:
            if(g.id)numbered=1;else plain=1;
            if(!hid_input(layout,g,&local,v,mouse!=0))return 0;
            break;
        case 0x90:case 0xb0:break;
        default:if(!(tag&12))return 0;
        }
        if(!(tag&12))local=(HidLocal){0};
    }
    if(sp||depth||(numbered&&plain)||layout->bytes>packet)return 0;
    for(unsigned i=0;i<layout->count;i++){
        HidReport *r=layout->report+i;
        if(r->x.width&&r->y.width)return 1;
    }
    return 0;
}
static int hid_delta(const uint8_t *p,HidAxis field){
    if(!field.width)return 0;
    unsigned shift=field.bit&7,n=(shift+field.width+7)/8,value=0;
    p+=field.bit/8;
    for(unsigned i=0;i<n;i++)value|=(unsigned)p[i]<<(8*i);
    unsigned sign=1u<<(field.width-1);
    value=(value>>shift)&(2*sign-1);
    return (int)(value^sign)-(int)sign;
}
static int hid_decode(const HidLayout *layout,const uint8_t *p,unsigned n,HidMotion *m){
    if(!n||!layout->count)return 0;
    unsigned id=0;
    if(layout->report[0].id){id=*p++;n--;}
    for(unsigned i=0;i<layout->count;i++){
        const HidReport *r=layout->report+i;
        if(r->id!=id)continue;
        if(n<(r->bits+7u)/8||!(r->x.width||r->y.width||r->wheel.width||r->buttons))return 0;
        m->x=hid_delta(p,r->x);m->y=hid_delta(p,r->y);m->wheel=hid_delta(p,r->wheel);
        m->buttons&=~(unsigned)r->buttons;
        for(unsigned mask=r->buttons;mask;mask&=mask-1){
            unsigned j=__builtin_ctz(mask),bit=r->button_bit[j];
            if(p[bit/8]&(1u<<(bit&7)))m->buttons|=1u<<j;
        }
        return 1;
    }
    return 0;
}
#endif
