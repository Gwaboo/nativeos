// One bounded response. No redirects, encodings or host supplied paths.
#pragma once
#include "client.h"
#include "../../packages/source.h"
#include <string.h>
enum { HEADER_LIMIT=4096 };
typedef struct { unsigned size,offset,length; uint8_t raw[HEADER_LIMIT+STORE_LIMIT]; } WebBody;
static int ascii_name(const uint8_t *p,unsigned n,const char *name){
    for(unsigned i=0;i<n;i++){
        unsigned c=p[i];
        if(c>='A'&&c<='Z')c+='a'-'A';
        if(!*name||c!=(unsigned char)*name++)return 0;
    }
    return !*name;
}
static int web_headers(WebBody *b){
    uint8_t *p=b->raw;
    unsigned i=0,end=b->offset;
    if(end<19||memcmp(p,"HTTP/1.1 200 ",13))return 0;
    while(i+2<end){
        unsigned start=i;
        while(i+1<end&&p[i]!='\r'){
            if(p[i]<32||p[i]>126)return 0;
            i++;
        }
        if(i+1>=end||p[i+1]!='\n')return 0;
        if(start){
            unsigned sep=start;
            while(sep<i&&p[sep]!=':'){if(p[sep]==' ')return 0;sep++;}
            if(sep==start||sep==i)return 0;
            unsigned n=sep-start;
            if(ascii_name(p+start,n,"transfer-encoding")||ascii_name(p+start,n,"content-encoding"))return 0;
            if(ascii_name(p+start,n,"content-length")){
                if(b->length)return 0;
                sep++;
                while(sep<i&&p[sep]==' ')sep++;
                while(sep<i){
                    if(p[sep]<'0'||p[sep]>'9')return 0;
                    b->length=b->length*10+p[sep++]-'0';
                    if(b->length>STORE_LIMIT)return 0;
                }
                if(b->length<257)return 0;
            }
        }
        i+=2;
    }
    return i+2==end&&b->length;
}
static int web_bytes(WebBody *b,const uint8_t *p,unsigned n){
    if(!n||n>sizeof b->raw-b->size)return -1;
    unsigned start=b->size;
    memcpy(b->raw+start,p,n);
    b->size+=n;
    if(!b->offset){
        for(unsigned i=start<3?0:start-3;i+4<=b->size;i++){
            if(memcmp(b->raw+i,"\r\n\r\n",4))continue;
            b->offset=i+4;
            if(b->offset>HEADER_LIMIT||!web_headers(b))return -1;
            break;
        }
        if(!b->offset)return b->size>=HEADER_LIMIT?-1:0;
    }
    unsigned used=b->size-b->offset;
    return used>b->length?-1:used==b->length;
}
