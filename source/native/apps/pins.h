#ifndef NATIVE_ELAPSED_PINS_H
#define NATIVE_ELAPSED_PINS_H
#include "../packages/seed/elapsed_pin.h"
#include "elapsed_pins.h"
static const unsigned char *elapsed_payload(unsigned version,unsigned *length){
    if(version==1){*length=sizeof elapsed_v1;return elapsed_v1;}
    if(version==2){*length=sizeof elapsed_v2;return elapsed_v2;}
    *length=0;return 0;
}
static inline int elapsed_equal(const unsigned char *a,const unsigned char *b,unsigned n){
    for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return 0;
    return 1;
}
// The reviewed distribution pin permits the same release on a different
// host compiler. Signing a catalogue grants no authority to add code pins.
static inline int elapsed_matches(unsigned version,const unsigned char *bytes,unsigned length){
    unsigned n;
    const unsigned char *pin=elapsed_payload(version,&n);
    if(!pin||!bytes)return 0;
    if(n==length&&elapsed_equal(bytes,pin,n))return 1;
    return version==2&&length==sizeof elapsed_release_v2&&elapsed_equal(bytes,elapsed_release_v2,length);
}
#endif
