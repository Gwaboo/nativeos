static unsigned acks,icmp_out;
// Fold the half-lease once when DHCP commits. Both RX and idle use the
// same wrap-safe deadline, even for an unusually long lease.
static UINT64 lease_due;
static inline UINT64 renewal_tick(UINT64 start,UINT32 seconds){
    UINT64 duration=ticks_seconds(seconds/2);
    return start+(duration>INT64_MAX?INT64_MAX:duration);
}
static int session_ended;
static int boot_loading=1;
#include "drivers/ethernet/events.h"
// Retain every successful word. An empty entropy pool yields immediately.
typedef struct {UINT64 *words;unsigned used;} SeedRequest;
static int seed_step(void *ctx){
    SeedRequest *r=ctx;
    while(r->used<4){
        UINT8 ok;
        UINT64 word;
        __asm__ volatile("rdseed %0; setc %1":"=r"(word),"=qm"(ok)::"cc");
        if(!ok)return IO_PENDING;
        r->words[r->used++]=word;
    }
    return IO_DONE;
}
static int new_seed(UINT64 seed[4]){
    if(cpu_leaf(0,0).a<7||!(cpu_leaf(7,0).b&(1u<<18)))return 0;
    SeedRequest r={seed,0};
    if(seed_step(&r)==IO_DONE)return 1;
    if(park_probe(seed_step,&r,NULL,ticks()+ticks_ms(10),ticks_us(20))==IO_DONE)return 1;
    for(unsigned i=0;i<4;i++)((volatile UINT64 *)seed)[i]=0;
    return 0;
}
void lab_display(UINT32 event){
    if(event<2)panel.ssh=event+1;
    if(event==2||event==3)panel.identify=event==2;
    paint_charts=1;
}
void lab_fault(void) __attribute__((noreturn));
void lab_fault(void){stop("Console stopped. Power cycle for Windows.");}

#include "network/return_path.h"
#include "network/web_route.h"
void lab_web_finish(unsigned failure);
static int engine_dispatch(void);
void lab_wait(uint64_t tcp_us);
// Only the current executor frame can register a transport callback.
// Return the next TCP service delay in microseconds. Zero means runnable.
typedef UINT64 (*TransportStep)(void *);
static UINT64 transport_due,transport_irq;
static TransportStep transport_step;
static void *transport_arg;
void lab_transport(TransportStep fn,void *arg){
    transport_step=fn;transport_arg=arg;transport_due=0;
}
int lab_read(const UINT8 **dst){
    if(session_ended)return -1;
    UINT64 now=ticks();
    if(quiet_until&&ether_quiet(now))return 0;
    if(!tick_before(now,lease_due)||!ether_online(now)){
        session_ended=1;
        return -1;
    }
    // smoltcp needs a free reply slot paired with each incoming token.
    if(dst&&!tx_credit())return 0;
    UINT8 *packet;
    UINTN n=receive(&packet);
    if(!n)return 0;
    if(dst){
        int len=tcp_input(packet,n);
        if(!len&&web_state==WEB_ACTIVE)len=web_input(packet,n);
        if(len){*dst=packet+14;return len;}
    }
    UINTN ans=respond(packet,n);
    int echo=ans&&be16(packet+12)==0x0800;
    if(ans&&send_reply(ans)&&echo)icmp_out++;
    release_rx();
    return 0;
}
void lab_release(void){release_rx();}
UINT8 *lab_tx(void){
    UINT8 *buf=tx_buffer();
    // Egress can fill the ring after the RX admission check. Arm TX on
    // that first failed reservation and retry only if credit already returned.
    if(!buf&&!tx_blocked&&tx_credit())buf=tx_buffer();
    if(buf&&tx_blocked)tx_resume();
    return buf?buf+14:NULL;
}
void lab_send(UINTN n){
    if(tcp_output(ring->out[wr],n)||(web_state==WEB_ACTIVE&&web_output(ring->out[wr],n)))send(n+14);
}
#include "session_stack.h"
// Change the listener only between clients. The transport unwinds on its
// own stack before the next turn starts it with the same lease and routes.
enum { SESSION_RECONFIGURE=2 };
static int ssh_paused,transport_tried;
static int ssh_available(void){
    // A keyed boot reserves its full stack before web-only reuse is allowed.
    return (ssh_paused||(web_online&&panel.ssh==1))&&provisioned&&
           !boot_loading&&!power_active&&!remote_job.run&&
           !established[0].port&&!established[1].port&&panel.ssh!=2&&
           web_state==WEB_IDLE&&!session_ended&&panel.phase==NET_ONLINE;
}
static void ssh_toggle(void){
    if(!ssh_available())return;
    ssh_paused=!ssh_paused;
    if(web_online)session_ended=SESSION_RECONFIGURE;
    else transport_tried=0;
}
static void online_start(void){
    lease_due=renewal_tick(ticks(),wired.lease);
    session_ended=transport_tried=0;
    ui_network(NET_ONLINE,link_mbps());
}
static void online_transport(void){
    UINT64 seed[4]={0};
    transport_tried=1;
    if(new_seed(seed)){
        web_online=1;
        network_session(wired.addr,provisioned&&!ssh_paused?console_keys:NULL,seed);
        web_online=0;
        if(web_state==WEB_PENDING||web_state==WEB_ACTIVE)lab_web_finish(3);
        for(int i=0;i<4;i++)((volatile UINT64 *)seed)[i]=0;
    }
    if(tx_blocked)tx_resume();
    if(!session_ended){panel.ssh=-1;paint_charts=1;}
}
static void online_end(void){
    timer_cancel(&command_wake);
    lab_listen();
    extern void ws_remote_end(void);
    ws_remote_end();
    quiet_until=phy_due=0;
    panel.ssh=panel.identify=0;
    paint_charts=1;
    if(session_ended==SESSION_RECONFIGURE)session_ended=transport_tried=0;
    else lease_due=0;
}
