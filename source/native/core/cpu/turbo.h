// Performance policy on the OptiPlex boot processor. Intel SDM vol. 4,
// IA32_MISC_ENABLE[38] = Turbo Mode Disable. Preserve every other bit.
#ifndef LAB_TURBO_H
#define LAB_TURBO_H
#include <stdint.h>
enum TurboState { TURBO_SKIPPED, TURBO_ALREADY, TURBO_ENABLED, TURBO_MISMATCH };
static enum TurboState turbo_state;

// Request the stock single-core Turbo ratio once, as a performance governor
// would. Do not change Turbo ratios, voltage, power limits or PROCHOT.
// IA32_PERF_CTL is ignored when hardware-managed P-states are enabled.
enum PerfMode { PERF_NONE, PERF_HWP, PERF_NO_EIST, PERF_LIMIT, PERF_REQUEST };
static uint32_t perf_result;
static uint32_t request_peak(CpuId cpu,uint64_t misc){
    if((cpu_leaf(6,0).a&128) && (cpu_counter(0x770)&1))return PERF_HWP;
    if(!(cpu.c&(1u<<7)) || !(misc&(1u<<16)))return PERF_NO_EIST;
    unsigned peak=cpu_counter(0x1ad)&255;
    if(peak!=31)return PERF_LIMIT|(peak<<8);
    uint64_t prior=cpu_counter(0x199);
    uint64_t target=(prior&~(UINT64_C(0xff00)|(UINT64_C(1)<<32)))|(peak<<8);
    if(prior!=target)write_perf_request(target);
    uint64_t result=cpu_counter(0x199);
    return PERF_REQUEST|(unsigned)(prior&0xff00)|((unsigned)(result&0xff00)<<8)|
           ((unsigned)(target==result)<<24);
}
// The BSP and the worker CPUs use the same ratio fields. Only the BSP
// publishes to the other cores. Each CPU checks its own readback.
enum { SPEED_NONE, SPEED_LEGACY, SPEED_HWP, SPEED_MOCK };
static unsigned speed_request(unsigned mode,unsigned ratio,int worker);
static int speed_allowed(void);
static uint32_t speed_caps;
static int apply_frequency(uint32_t mhz,uint32_t *state);
#ifdef LAB_SPEED_TEST
static int speed_post(unsigned ratio){return ratio>=8&&ratio<=31;}
static unsigned speed_confirmed(unsigned ratio){return speed_post(ratio)?4:0;}
#else
#include "speed.h"
#endif
static unsigned speed_request(unsigned mode,unsigned ratio,int worker){
    if(ratio<8||ratio>31)return 0;
    if(mode==SPEED_MOCK&&worker)return ratio;
    if(mode!=SPEED_LEGACY&&mode!=SPEED_HWP)return 0;
    int hwp=mode==SPEED_HWP;
    unsigned reg=hwp?0x774:0x199;
    uint64_t old=cpu_counter(reg);
    uint64_t desired=hwp?(old&~UINT64_C(0x40000ffffff))|(ratio*0x10101u):
                         (old&~UINT64_C(0x10000ff00))|(ratio<<8);
    if(!hwp&&ratio==8)desired|=UINT64_C(1)<<32;
    if(!worker&&!speed_post(ratio))return 0;
    if(worker||old!=desired){
        if(hwp)write_speed_request(desired);
        else write_perf_request(desired);
    }
    uint64_t mask=worker?(hwp?0xffffffu:UINT64_C(0x10000ff00)):UINT64_MAX;
    return ((cpu_counter(reg)^desired)&mask)?0:ratio;
}
static int speed_allowed(void){
    return (turbo_state==TURBO_ENABLED||turbo_state==TURBO_ALREADY)&&
           (perf_result&255)==PERF_REQUEST&&(perf_result>>24);
}
// A query leaves the requested speed untouched.
static int apply_frequency(uint32_t mhz,uint32_t *state){
    if(!speed_allowed()||(mhz&&(mhz<800||mhz>3100||mhz%100)))return 0;
    uint64_t bins=cpu_counter(0x1ad);
    if((bins&255)!=31)return 0;
    unsigned ratio=mhz/100;
    if(speed_caps){
        unsigned min=speed_caps>>24;
        if((speed_caps&255)<31||min>31)return 0;
        if(mhz&&ratio<min)ratio=min;
    }
    unsigned mode=speed_caps?SPEED_HWP:SPEED_LEGACY;
    if(mhz&&!speed_request(mode,ratio,0))return 0;
    unsigned actual=(cpu_counter(speed_caps?0x774:0x199)>>8)&255;
    state[0]=actual*100;
    state[1]=(uint32_t)bins;
    state[2]=speed_confirmed(actual);
    state[3]=speed_caps;
    return !mhz||actual==ratio;
}
int lab_frequency(uint32_t mhz,uint32_t *state){
    if(!apply_frequency(mhz,state))return 0;
#ifndef LAB_SPEED_TEST
    if(mhz)save_frequency(state[0]);
#endif
    return 1;
}
static int turbo_brand(const uint8_t brand[48]){
    static const char sku[]="i5-6500T";
    for(unsigned i=0;i+sizeof(sku)<=48;i++){
        if(i && brand[i-1]!=' ')continue;
        unsigned n=0;
        while(n<sizeof(sku)-1 && brand[i+n]==sku[n])n++;
        if(n==sizeof(sku)-1 && (!brand[i+n]||brand[i+n]==' '))return 1;
    }
    return 0;
}
static enum TurboState start_turbo(int dell_boot_volume){
    if(!dell_boot_volume)return TURBO_SKIPPED;
    CpuId vendor=cpu_leaf(0,0),cpu=cpu_leaf(1,0);
    if(!dell_skylake(vendor,cpu)||vendor.a<0x16||
       cpu_leaf(0x80000000,0).a<0x80000004||
       (cpu_leaf(0x16,0).b&65535)!=3100)return TURBO_SKIPPED;
    uint8_t brand[48];
    cpu_brand(brand);
    if(!turbo_brand(brand))return TURBO_SKIPPED;

    const uint64_t mask=UINT64_C(1)<<38;
    uint64_t original=cpu_counter(0x1a0);
    uint64_t desired=original&~mask;
    if(original!=desired)write_turbo_setting(desired);
    if(cpu_counter(0x1a0)!=desired || !(cpu_leaf(6,0).a&2))
        return TURBO_MISMATCH;
    perf_result=request_peak(cpu,desired);
    return original==desired?TURBO_ALREADY:TURBO_ENABLED;
}
#endif
