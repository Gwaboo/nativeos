// Run locally on each processor after firmware handoff. All IRQ handlers
// use integer registers only. There are no tasks with shared vector state.
#include <cpuid.h>
#include "fir.h"
#include "../memory/copy.h"
static uint64_t vector_time(void){
    uint32_t lo,hi;
    __asm__ volatile("lfence;rdtsc;lfence":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}
static uint64_t xcr_read(void){
    uint32_t lo,hi;
    __asm__ volatile("xgetbv":"=a"(lo),"=d"(hi):"c"(0):"memory");
    return ((uint64_t)hi<<32)|lo;
}
static unsigned vector_enable(Simd *out){
    uint64_t cr0,cr4;
    __asm__ volatile("mov %%cr0,%0;mov %%cr4,%1":"=r"(cr0),"=r"(cr4));
    cr0=(cr0&~12ULL)|0x22;
    cr4|=0x600;
    __asm__ volatile("mov %0,%%cr0;mov %1,%%cr4;fninit"::"r"(cr0),"r"(cr4):"memory");
    _mm_setcsr(0x1f80);
    unsigned max=__get_cpuid_max(0,0),a,b,c,d;
    __cpuid(1,a,b,c,d);
    if(max<13||(c&0x14000000u)!=0x14000000u)return SIMD_SSE2;
    __cpuid_count(13,0,a,b,c,d);
    if((a&7)!=7)return SIMD_SSE2;
    cr4|=1u<<18;
    __asm__ volatile("mov %0,%%cr4"::"r"(cr4):"memory");
    __cpuid(1,a,b,c,d);
    if(!(c&(1u<<27)))return SIMD_SSE2;
    unsigned leaf1=c;
    uint64_t original=xcr_read(),next=original|7;
    if(original!=next)
        __asm__ volatile("xsetbv"::"c"(0),"a"((uint32_t)next),"d"((uint32_t)(next>>32)):"memory");
    out->xcr0=xcr_read();
    __cpuid_count(7,0,a,b,c,d);
    return simd_mask(leaf1,b,out->xcr0);
}
void simd_setup(Simd *out){
    out->bits=sizeof(void *)*8;
    out->enabled=vector_enable(out);
    uint32_t input[JOB_BATCH+4] __attribute__((aligned(32)));
    for(unsigned i=0;i<JOB_BATCH+4;i++)input[i]=((i*7321u)^(i*133u+171u))&65535;
    unsigned allowed=out->enabled;
    if(allowed&SIMD_AVX){
        uint32_t dst[65];
        copy_avx(dst,input,sizeof(dst));
        for(unsigned i=0;i<32;i++)if(input[i]!=dst[i])allowed=SIMD_SSE2;
        out->verified=allowed&SIMD_AVX;
    }
    const unsigned flags[FIR_PATHS]={SIMD_SSE2,SIMD_AVX2,SIMD_FMA};
    uint32_t reference=fir_scalar(input);
    uint64_t times[FIR_PATHS][5];
    for(unsigned trial=0;trial<5;trial++)for(unsigned j=0;j<FIR_PATHS;j++){
        unsigned k=(j+trial)%FIR_PATHS,flag=flags[k];
        if(!(allowed&flag))continue;
        uint32_t result=0;
        uint64_t start=vector_time();
        for(unsigned i=0;i<8;i++){
            __asm__ volatile("":::"memory");
            result+=fir_run(k,input);
        }
        uint64_t delta=vector_time()-start;
        if(result!=reference*8||!delta){allowed&=~flag;continue;}
        unsigned i=trial;
        while(i&&times[k][i-1]>delta){times[k][i]=times[k][i-1];i--;}
        times[k][i]=delta;
    }
    uint64_t best=UINT64_MAX;
    for(unsigned k=0;k<FIR_PATHS;k++)if(allowed&flags[k]){
        out->verified|=flags[k];
        out->cycles[k]=times[k][2];
        if(out->cycles[k]<best){best=out->cycles[k];out->selected=k;}
    }
}
void worker_enter(uint8_t *page){
    simd_setup((Simd *)(page+JOB_SIMD));
}
