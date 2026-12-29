// The compiler and the workspace loader share this flat image format.
// The entry offset is little-endian, relative to the first instruction.
#ifndef NATIVE_NX64_IMAGE_H
#define NATIVE_NX64_IMAGE_H
#include <stdint.h>
enum { NX64_HEADER=8, NX_MAX=65536, NX64_CAP=NX64_HEADER+NX_MAX };
// NW1 windows and NRD1 drivers share the same private data layout.
enum { NX_MAIL_OFFSET=NX_MAX-512, NX_OUTPUT_SIZE=48, NX_MAIL_SIZE=NX_MAX-NX_MAIL_OFFSET-NX_OUTPUT_SIZE };
enum { NX64_RETURNED=1, NX64_OPENED=2 };
static inline int nx_printable(const char *p,unsigned cap){
    for(unsigned i=0;i<cap;i++){
        if(!p[i])return 1;
        if(p[i]<32||p[i]>126)return 0;
    }
    return 0;
}
static inline int nx64_image(const uint8_t *file,unsigned length,unsigned *entry){
    if(!file||length<=NX64_HEADER||length>NX64_CAP||
       file[0]!='N'||file[1]!='X'||file[2]!='6'||file[3]!='4')return 0;
    uint32_t offset;
    __builtin_memcpy(&offset,file+4,4);
    if(offset>=length-NX64_HEADER)return 0;
    *entry=offset;
    return 1;
}
#endif
