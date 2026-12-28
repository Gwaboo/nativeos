#include <stddef.h>
void *memmove(void *dst,const void *src,size_t n){
    unsigned char *d=dst;
    const unsigned char *s=src;
    if((size_t)d<(size_t)s){for(size_t i=0;i<n;i++)d[i]=s[i];}
    else{while(n){--n;d[n]=s[n];}}
    return dst;
}
int bcmp(const void *x,const void *y,size_t n){
    const unsigned char *a=x,*b=y;
    unsigned diff=0;
    for(size_t i=0;i<n;i++)diff|=a[i]^b[i];
    return (int)diff;
}
