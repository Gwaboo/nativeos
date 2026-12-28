// Boot performance policy and read-only measurements on the boot processor.
// See Intel SDM vol. 2 CPUID/RDTSC and vol. 4 Skylake MSRs.
#ifndef LAB_TELEMETRY_H
#define LAB_TELEMETRY_H
#include "core/timers/gap.h"
#include "active_clock.h"

typedef struct { uint32_t a,b,c,d; } CpuId;
static CpuId cpu_leaf(uint32_t leaf,uint32_t sub){
    CpuId r;
    __asm__ volatile("cpuid":"=a"(r.a),"=b"(r.b),"=c"(r.c),"=d"(r.d)
                     :"a"(leaf),"c"(sub):"memory");
    return r;
}
static inline uint64_t ordered_time(void){
    uint32_t a,d;
    __asm__ volatile("lfence; rdtsc; lfence":"=a"(a),"=d"(d)::"memory");
    return ((uint64_t)d<<32)|a;
}
static inline uint64_t cpu_counter(uint32_t reg){
    uint32_t a,d;
    __asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(reg):"memory");
    return ((uint64_t)d<<32)|a;
}
static ActiveClock active_sample(void){
    uint64_t m=cpu_counter(0xe7);
    return (ActiveClock){cpu_counter(0xe8),m};
}
static uint32_t reference_mhz(uint32_t nominal){
    return nominal?nominal:(uint32_t)((hz+500000)/1000000);
}
// CPUID, model and virtualization checks precede every path to RDMSR.
// No client-controlled register numbers. SSH measurements are read-only.
static int dell_skylake(CpuId vendor,CpuId cpu){
    return vendor.b==0x756e6547 && vendor.d==0x49656e69 && vendor.c==0x6c65746e &&
           cpu.a==0x506e3 && (cpu.d&(1u<<5)) && !(cpu.c&(1u<<31));
}
static void cpu_brand(uint8_t *brand){
    for(unsigned i=0;i<3;i++){
        CpuId b=cpu_leaf(0x80000002+i,0);
        const uint8_t *s=(const uint8_t*)&b;
        for(unsigned j=0;j<16;j++)brand[i*16+j]=s[j];
    }
}
static void write_turbo_setting(uint64_t desired){
    __asm__ volatile("wrmsr"::"c"(0x1a0u),"a"((uint32_t)desired),
                      "d"((uint32_t)(desired>>32)):"memory");
}
static void write_perf_request(uint64_t desired){
    __asm__ volatile("wrmsr"::"c"(0x199u),"a"((uint32_t)desired),
                      "d"((uint32_t)(desired>>32)):"memory");
}
static void write_speed_request(uint64_t desired){
    __asm__ volatile("wrmsr"::"c"(0x774u),"a"((uint32_t)desired),
                      "d"((uint32_t)(desired>>32)):"memory");
}
#include "turbo.h"
static void cpu_report(uint64_t *v,uint8_t *brand,CpuId vendor,CpuId cpu,
                       CpuId power,int supported){
    uint32_t ext=cpu_leaf(0x80000000,0).a;
    if(ext>=0x80000004)cpu_brand(brand);
    v[9]=turbo_state;
    v[11]=perf_result;
    v[10]=(power.a>>1)&1;
    v[0]=cpu.a;v[1]=cpu.b>>24;
    if(vendor.a>=0xb){
        unsigned smt=cpu_leaf(0xb,0).b&65535;
        unsigned logical=cpu_leaf(0xb,1).b&65535;
        if(smt&&logical&&!(logical%smt)){v[2]=logical/smt;v[3]=logical;}
    }
    if(vendor.a>=0x16){
        CpuId freq=cpu_leaf(0x16,0);
        v[4]=freq.a&65535;v[5]=freq.b&65535;
    }
    v[6]=hz;
    v[7]=ext>=0x80000007 && (cpu_leaf(0x80000007,0).d&(1u<<8));
    if(supported && (power.c&1)){
        ActiveClock before=active_sample();
        uint64_t t=ordered_time();
        while(ordered_time()-t<hz/100)__asm__ volatile("pause");
        v[8]=active_mhz(before,active_sample(),reference_mhz(v[4]));
    }
}
static void jitter_report(uint64_t *v,int supported){
    Gaps g={0};
    uint64_t per_us=(hz+999999)/1000000;
    uint64_t window=hz/10;
    // Warm the code and histogram before the timed interval.
    for(unsigned i=0;i<1024;i++)(void)ordered_time();
    uint32_t smi=supported?(uint32_t)cpu_counter(0x34):0;
    uint64_t start=ordered_time(),last=start;
    do{
        uint64_t now=ordered_time();
        add_gap(&g,now-last,per_us);
        last=now;
    }while(last-start<window);
    if(supported){
        v[9]=1;
        v[10]=(uint32_t)(cpu_counter(0x34)-smi);
    }
    v[0]=hz;v[1]=last-start;v[2]=g.count;
    v[3]=percentile(&g,50);v[4]=percentile(&g,99);
    v[5]=g.worst;v[6]=g.us1;v[7]=g.us10;v[8]=g.us100;
}
// Callers zero-initialize v[12] and brand[48]. Mode 0=CPU, 1=DTS, 2=gaps, 3=limits.
int lab_telemetry(unsigned mode,uint64_t *v,uint8_t *brand){
    CpuId vendor=cpu_leaf(0,0),cpu=cpu_leaf(1,0),power={0};
    if(vendor.a>=6)power=cpu_leaf(6,0);
    int supported=dell_skylake(vendor,cpu);
    if(mode==0)cpu_report(v,brand,vendor,cpu,power,supported);
    else if(mode==1){
        if(!supported||!(power.a&1))return 0;
        v[0]=(cpu_counter(0x1a2)>>16)&255;
        v[1]=(uint32_t)cpu_counter(0x19c);
        if(power.a&(1u<<6))v[2]=(uint32_t)cpu_counter(0x1b1);
        if(!v[0]||v[0]>127)return 0;
    }else if(mode==2 && (cpu.d&16) && hz>=1000000 && hz<=20000000000ULL){
        jitter_report(v,supported);
    }else if(mode==3){
        if(!supported||!(power.a&1))return 0;
        // Skylake-S: live reason bits in the low word, sticky log above.
        // Observe a short busy interval without writing or clearing any MSR.
        uint64_t start=ordered_time();
        uint64_t aperf=(power.c&1)?cpu_counter(0xe8):0;
        for(unsigned i=0;i<100;i++){
            uint32_t reasons=(uint32_t)cpu_counter(0x64f);
            uint32_t status=(uint32_t)cpu_counter(0x19c);
            v[0]+=reasons&1;
            v[1]+=(status>>2)&1;
            v[2]+=(reasons>>1)&1;
            v[3]+=(reasons>>10)&1;
            v[4]+=(reasons>>11)&1;
            v[5]+=(reasons>>6)&1;
            v[6]+=(reasons>>7)&1;
            v[7]|=reasons&0xffff;
            v[8]=reasons>>16;
            v[9]=status&0xffff;
            while(ordered_time()-start<(i+1)*hz/10000)__asm__ volatile("pause");
        }
        if(power.c&1){
            uint64_t cycles=cpu_counter(0xe8)-aperf;
            uint64_t elapsed=ordered_time()-start;
            if(elapsed && cycles<1000000000)
                v[10]=(cycles*((hz+500)/1000)/elapsed+500)/1000;
        }
        v[11]=(cpu_counter(0xce)>>8)&255;
    }else return 0;
    return 1;
}

// The desktop consumes the same validated samples as the console.
// Only the first sample needs a delay. Later updates use elapsed work.
static ActiveClock previous_clock;
static uint32_t clock_ref;
static void cpu_monitor_start(void){
    CpuId vendor=cpu_leaf(0,0);
    clock_ref=0;
    if(dell_skylake(vendor,cpu_leaf(1,0))&&vendor.a>=6&&(cpu_leaf(6,0).c&1)){
        clock_ref=reference_mhz(vendor.a>=0x16?cpu_leaf(0x16,0).a&65535:0);
        previous_clock=active_sample();
        waitms(10); // Initial reading only. Updates never wake the CPU to measure.
    }
}
static void cpu_monitor_sample(uint32_t *mhz,uint32_t *temperature){
    if(clock_ref){
        ActiveClock now=active_sample();
        *mhz=active_mhz(previous_clock,now,clock_ref);
        previous_clock=now;
    }
    uint64_t v[12]={0};
    uint8_t brand[48]={0};
    *temperature=0;
    if(lab_telemetry(1,v,brand)&&(v[1]&(1u<<31))){
        unsigned margin=(v[1]>>16)&127;
        if(margin<v[0])*temperature=v[0]-margin;
    }
}
#endif
