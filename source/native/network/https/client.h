#pragma once
#include <stdint.h>
#include "../../packages/source.h"
// One public response, owned first by the boot downloader and then by
// Native. A completed transfer remains immutable until Store consumes it.
enum { HEADER_LIMIT=4096 };
typedef struct { unsigned size,offset,length; uint8_t raw[HEADER_LIMIT+STORE_LIMIT]; } WebBody;
extern WebBody web_response;
static inline int web_complete(const WebBody *b){
    return b->offset<=HEADER_LIMIT&&b->length>256&&b->length<=STORE_LIMIT&&b->size==b->offset+b->length;
}
enum { TLS_SEND=1, TLS_RECV=2, TLS_AGAIN=3 };
int native_tls_begin(const uint8_t *entropy,uint64_t utc);
int native_tls_io(uint8_t **ptr,unsigned *size);
void native_tls_ack(int op,unsigned n);
void native_tls_clear(void);
