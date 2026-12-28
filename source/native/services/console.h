static unsigned acks,icmp_out;
static UINT64 lease_start;
static int session_ended;
#include "drivers/ethernet/events.h"
static int new_seed(UINT64 seed[4]){
    UINT32 a=0,b,c=0,d;
    __asm__ volatile("cpuid":"+a"(a),"=b"(b),"+c"(c),"=d"(d));
    if(a<7)return 0;
    a=7;c=0;
    __asm__ volatile("cpuid":"+a"(a),"=b"(b),"+c"(c),"=d"(d));
    if(!(b&(1u<<18)))return 0;
    for(int i=0;i<4;i++){
        UINT8 ok=0;
        for(int j=0;j<10000&&!ok;j++){
            __asm__ volatile("rdseed %0; setc %1":"=r"(seed[i]),"=qm"(ok)::"cc");
            if(!ok)__asm__ volatile("pause");
        }
        if(!ok)return 0;
    }
    return 1;
}
void lab_stats(UINT32 *s){
    UINT32 a=1,b,c,d;
    __asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
    s[0]=addr;s[1]=b>>24;s[2]=screen.width;s[3]=screen.height;
    s[4]=link_mbps();s[5]=acks;
    s[6]=frames;s[7]=sent;s[8]=dropped;s[9]=overflows;s[10]=icmp_out;s[11]=panel.mhz;
}
void lab_display(UINT32 event){
    if(event<2)panel.ssh=event+1;
    if(event==2||event==3)panel.identify=event==2;
    desktop_draw();
}
void lab_fault(void) __attribute__((noreturn));
void lab_fault(void){stop("Console stopped. Power cycle for Windows.");}

#include "network/return_path.h"
// Process ARP, ping and counters even while waiting for SSH client input.
static void usb_online(void);
static void usb_service(void);
static void service_local(void){
    usb_service();
    desktop_tick();
    dashboard_tick();
}
int lab_read(UINT8 *dst){
    service_local();
    if(link_changed()||!link_mbps()||(ticks()-lease_start)/hz>=lease/2){
        session_ended=1;
        return -1;
    }
    UINTN n=receive();
    if(!n)return 0;
    if(dst){
        int len=tcp_input(n,dst);
        if(len)return len;
    }
    UINTN ans=respond(n);
    if(ans && send(ans) && be16(tx+12)==0x0800)icmp_out++;
    return 0;
}
void lab_send(const UINT8 *ip,UINTN n){
    if(tcp_output(ip,n))send(n+14);
}
extern void on_stack(UINT32 ip,const UINT8 *keys,const UINT64 *seed,void *top);
static void online_loop(void){
    UINT64 seed[4]={0};
    lease_start=ticks();
    session_ended=0;
    dashboard_network(NET_ONLINE,link_mbps());
    if(provisioned && stack_top && new_seed(seed)){
        on_stack(addr,console_keys,seed,stack_top);
        for(int i=0;i<4;i++)((volatile UINT64 *)seed)[i]=0;
    }
    if(!session_ended){
        panel.ssh=-1;desktop_draw();
        while(lab_read(NULL)>=0)lab_wait(200000);
    }
    lab_listen(); // Forget the return hop, including on a lost link.
    extern void ws_end(void);
    ws_end();
}
