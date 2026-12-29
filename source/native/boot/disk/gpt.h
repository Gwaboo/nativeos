#pragma once
#include "../../filesystem/volume.h"
static int dp_zero(const uint8_t *b,unsigned bytes){
    while(bytes>=8){
        uint64_t word;
        __builtin_memcpy(&word,b,8);
        if(word)return 0;
        b+=8;bytes-=8;
    }
    while(bytes--)if(*b++)return 0;
    return 1;
}
static uint32_t dp_header_crc(const uint8_t *h){
    const uint8_t zeros[4]={0};
    return ~crc_feed(crc_feed(crc_feed(~0u,h,16),zeros,4),h+20,72);
}
// Both paths validate GPT on 512-byte sectors and check both header CRCs.
// The writer additionally checks reserved fields, MBR and full table equality.
static int dp_header_valid(const uint8_t *h,uint64_t blocks,unsigned backup){
    return h&&same_bytes(h,(const uint8_t *)"EFI PART",8)&&u32le(h+8)==0x10000&&
        u32le(h+12)==92&&u32le(h+16)==dp_header_crc(h)&&
        u64le(h+24)==(backup?blocks-1:1)&&u64le(h+32)==(backup?1:blocks-1)&&
        u64le(h+40)>=34&&u64le(h+48)<blocks-33&&u64le(h+40)<=u64le(h+48)&&
        !dp_zero(h+56,16)&&u64le(h+72)==(backup?blocks-33:2)&&
        u32le(h+80)==128&&u32le(h+84)==128;
}
