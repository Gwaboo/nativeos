// x86-64 SSE2. Ordinary RAM only. Consume every byte of an overlapping
// block before overwriting any of it, and never read past the requested end.
#ifndef LAB_COPY_H
#define LAB_COPY_H
#include <stdint.h>
#include <stddef.h>
#include <emmintrin.h>
static inline void copy_block(unsigned char *d,const unsigned char *s){
    __m128i x=_mm_loadu_si128((const __m128i *)s);
    _mm_storeu_si128((__m128i *)d,x);
}
static inline void *copy_forward(void *dst,const void *src,size_t n){
    unsigned char *d=dst;
    const unsigned char *s=src;
    while(n>=64){
        copy_block(d,s);copy_block(d+16,s+16);
        copy_block(d+32,s+32);copy_block(d+48,s+48);
        d+=64;s+=64;n-=64;
    }
    while(n>=16){copy_block(d,s);d+=16;s+=16;n-=16;}
    while(n--)*d++=*s++;
    return dst;
}
static inline void *copy_move(void *dst,const void *src,size_t n){
    unsigned char *d=dst;
    const unsigned char *s=src;
    if(d==s||!n)return dst;
    if((uintptr_t)d-(uintptr_t)s>=n)return copy_forward(d,s,n);
    while(n>=16){n-=16;copy_block(d+n,s+n);}
    while(n){--n;d[n]=s[n];}
    return dst;
}
#endif
