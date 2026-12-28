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
int memcmp(const void *x,const void *y,size_t n){
    const unsigned char *a=x,*b=y;
    for(size_t i=0;i<n;i++)if(a[i]!=b[i])return a[i]-b[i];
    return 0;
}
char *strchr(const char *s,int ch){
    do{if(*s==(char)ch)return (char *)s;}while(*s++);
    return NULL;
}

int strcmp(const char *a,const char *b){
    while(*a && *a==*b){a++;b++;}
    return (unsigned char)*a-(unsigned char)*b;
}
char *strcpy(char *d,const char *s){
    char *out=d;while((*d++=*s++)){}return out;
}
