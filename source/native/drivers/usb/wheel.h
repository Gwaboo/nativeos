// Recognise a boot-compatible three-button prefix plus a signed relative
// wheel. Select HID report protocol only for this bounded layout. Devices
// with unknown layouts retain their existing boot-protocol behaviour.
#ifndef LAB_WHEEL_H
#define LAB_WHEEL_H
#include <stdint.h>
static int mouse_report(const uint8_t *d,unsigned n,unsigned packet){
    unsigned page=0,width=0,count=0,bits=0,id=0,buttons=0,axes=0;
    unsigned usages[8]={0},used=0,first=0,last=0;
    for(unsigned pos=0;pos<n;){
        unsigned tag=d[pos++],size=tag&3,u=0;
        if(size==3)size=4;
        if(tag==254||size>n-pos)return -1;
        for(unsigned i=0;i<size;i++)u|=(unsigned)d[pos++]<<(8*i);
        switch(tag&252){
        case 0x04:page=u;break;
        case 0x74:width=u;break;
        case 0x94:count=u;break;
        case 0x84:if(id||bits||!u||u>255)return -1;id=u;break;
        case 0xa4:case 0xb4:case 0xa8:return -1;
        case 0x08:if(used<8)usages[used++]=u;break;
        case 0x18:first=u;break;
        case 0x28:last=u;break;
        case 0x80:
            if(!width||width>32||!count||count>64||bits+width*count>64)return -1;
            if(!bits){
                if(page!=9||width!=1||count<3||count>8||(u&7)!=2)return -1;
                buttons=(first==1&&last>=3)||(used>=3&&usages[0]==1&&usages[1]==2&&usages[2]==3);
            }else if(bits<8){
                if(!(u&1)||bits+width*count!=8)return -1;
            }else if(bits<32){
                if(page!=1||width!=8||(u&7)!=6)return -1;
                for(unsigned i=0;i<count&&axes<3;i++){
                    unsigned usage=i<used?usages[i]:0;
                    if(usage!=(axes==0?0x30u:axes==1?0x31u:0x38u))return -1;
                    axes++;
                }
            }
            bits+=width*count;
            break;
        }
        if((tag&12)==0)used=first=last=0;
    }
    if(!buttons||axes!=3||(bits+7)/8+!!id>packet)return -1;
    return (int)id;
}
#endif
