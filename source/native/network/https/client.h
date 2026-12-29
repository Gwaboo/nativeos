#pragma once
#include <stdint.h>
enum { HTTPS_MAX=8192, TLS_SEND=1, TLS_RECV=2, TLS_AGAIN=3 };
int native_tls_begin(const uint8_t *entropy,uint64_t utc);
int native_tls_io(uint8_t **ptr,unsigned *size);
void native_tls_ack(int op,unsigned n);
const uint8_t *native_tls_result(unsigned *n);
void native_tls_clear(void);
