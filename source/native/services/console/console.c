#include "lwip/init.h"
#include "lwip/tcp.h"
#include "lwip/dns.h"
#include "lwip/timeouts.h"
#include "lwip/priv/tcp_priv.h"
#include <crypto_hash_sha256.h>
#include <crypto_sign_ed25519.h>
#include <crypto_core_ed25519.h>
#include <crypto_scalarmult_curve25519.h>
#include <crypto_stream_chacha20.h>
#include <crypto_onetimeauth_poly1305.h>
#include <utils.h>
#include <string.h>
#include "version.h"
#include "../../core/continuation.h"
#include "commands.h"

uint64_t lab_time(void);
void lab_wait(uint64_t);
int lab_service(int);
void lab_transport(uint64_t (*)(void *),void *);
int lab_read(const uint8_t **);
void lab_release(void);
uint8_t *lab_tx(void);
void lab_send(size_t);
void lab_listen(void);
void lab_keep_path(uint32_t,uint16_t);
void lab_display(uint32_t);
void lab_reboot(void);
void lab_poweroff(void);
void lab_fault(void) __attribute__((noreturn));
#include "offload.h"
int lab_wifi_join(const uint8_t *,size_t,const uint8_t *);
int ws_remote_active(void);
void ws_remote_end(void);

typedef uint8_t Byte;
static Byte random_key[32];
static uint64_t nonce;
static void random_bytes(void *dst,size_t len){
    uint64_t n=++nonce;
    if(!n||crypto_stream_chacha20(dst,len,(const Byte *)&n,random_key))lab_fault();
}
uint32_t net_random(void){uint32_t n;random_bytes(&n,sizeof n);return n;}
uint32_t sys_now(void){return lab_time();}
void sodium_misuse(void){lab_fault();}

typedef struct {
    struct tcp_pcb *pcb;
    struct pbuf *input;
    unsigned offset;
    int eof;
} Stream;
static struct netif nic;
static int initialized,link_down,received;
static uint64_t next_check;
static err_t output(struct netif *dev,struct pbuf *p,const ip4_addr_t *dst){
    (void)dev;(void)dst;
    if(p->tot_len>1500)return ERR_BUF;
    Byte *out=lab_tx();
    if(!out)return ERR_MEM;
    pbuf_copy_partial(p,out,p->tot_len,0);
    lab_send(p->tot_len);
    return ERR_OK;
}
static err_t interface_up(struct netif *dev){
    dev->name[0]='n';dev->name[1]='o';
    dev->output=output;dev->mtu=1500;
    dev->flags=NETIF_FLAG_UP|NETIF_FLAG_LINK_UP;
    return ERR_OK;
}
static err_t incoming(void *arg,struct tcp_pcb *pcb,struct pbuf *p,err_t err){
    Stream *s=arg;
    if(!p){s->eof=1;return ERR_OK;}
    if(err!=ERR_OK)return err;
    if(!s->input)s->input=p;
    else pbuf_cat(s->input,p);
    tcp_ack_now(pcb);
    return ERR_OK;
}
static void lost(void *arg,err_t err){
    (void)err;
    Stream *s=arg;
    s->pcb=NULL;s->eof=1;
}
static void attach(Stream *s,struct tcp_pcb *pcb){
    *s=(Stream){.pcb=pcb};
    tcp_arg(pcb,s);tcp_err(pcb,lost);tcp_recv(pcb,incoming);
    tcp_nagle_disable(pcb);
}
static void detach(Stream *s,int reset){
    if(s->input)pbuf_free(s->input);
    if(s->pcb){
        tcp_arg(s->pcb,NULL);tcp_err(s->pcb,NULL);tcp_recv(s->pcb,NULL);
        if(reset||tcp_close(s->pcb)!=ERR_OK)tcp_abort(s->pcb);
    }
    *s=(Stream){0};
}
// Zero parks, a negative result terminates the transaction.
static int pull(Stream *s,Byte *dst,unsigned n){
    if(!s->input)return !s->pcb||s->eof?-1:0;
    struct pbuf *p=s->input;
    unsigned take=p->tot_len-s->offset;
    if(take>n)take=n;
    pbuf_copy_partial(p,dst,take,s->offset);
    s->offset+=take;
    while(p&&s->offset>=p->len){
        s->offset-=p->len;
        s->input=p->next;p->next=NULL;pbuf_free(p);p=s->input;
    }
    if(s->pcb)tcp_recved(s->pcb,take);
    return take;
}
static int push(Stream *s,const Byte *src,unsigned n){
    if(!s->pcb)return -1;
    if(n>tcp_sndbuf(s->pcb))n=tcp_sndbuf(s->pcb);
    if(!n)return 0;
    err_t e=tcp_write(s->pcb,src,n,TCP_WRITE_FLAG_COPY);
    if(e==ERR_MEM)return 0;
    if(e!=ERR_OK)return -1;
    tcp_output(s->pcb);
    return n;
}
// Only the IP layer runs on a borrowed stack. The RX descriptor returns
// before any application or filesystem callback can take ownership.
static uint64_t progress(void *arg){
    (void)arg;
    const Byte *pkt=NULL;
    int n=lab_read(&pkt);
    if(n<0){link_down=1;return 0;}
    if(n>0){
        struct pbuf *p=pkt&&n<=1500?pbuf_alloc(PBUF_RAW,n,PBUF_POOL):NULL;
        if(p)pbuf_take(p,pkt,n);
        lab_release();
        if(p)ip4_input(p,&nic);
        received=1;
    }
    sys_check_timeouts();
    uint64_t ms=sys_timeouts_sleeptime();
    if(ms>1000)ms=1000;
    if(next_check!=UINT64_MAX){
        uint64_t now=lab_time();
        if(next_check<=now)return 0;
        if(ms>next_check-now)ms=next_check-now;
    }
    return ms*1000;
}
#include "web.h"
#include "ssh.h"
#include "channel.h"

static err_t accept_peer(void *ctx,struct tcp_pcb *pcb,err_t err){
    (void)ctx;
    if(!pcb||err!=ERR_OK)return ERR_VAL;
    for(unsigned i=0;i<2;i++){
        Peer *p=server->peer+i;
        if(p->active)continue;
        attach(&p->stream,pcb);
        p->started=lab_time();
        p->active=p->again=1;
        p->sp=io_frame_pages(p->stack,STACK_PAGES,serve);
        return ERR_OK;
    }
    tcp_abort(pcb);
    return ERR_ABRT;
}
static void deadline(uint64_t at){if(at<next_check)next_check=at;}
static void release_peer(Peer *p){
    unsigned power=p->power;
    detach(&p->stream,0);
    if(server->primary==p)server->primary=NULL;
    Peer *other=server->peer+(p==server->peer);
    if(!other->role)lab_display(0);
    struct tcp_pcb *q=other->stream.pcb;
    if(!q){
        for(q=tcp_active_pcbs;q;q=q->next)
            if(q->local_port==2222&&q->state==SYN_RCVD)break;
    }
    lab_keep_path(q?lwip_ntohl(q->remote_ip.addr):0,q?q->remote_port:0);
    sodium_memzero(p,sizeof *p);
    if(power==1)lab_reboot();
    if(power==2)lab_poweroff();
}
static void run_peer(Peer *p){
    if(!p||!p->active)return;
    uint64_t now=lab_time(),end=p->started+(p->role?900000:20000);
    p->again=0;
    if(!p->finished&&p->stream.pcb&&now<end){
        deadline(end);
        current=p;
        io_switch(&p->sp);
        current=NULL;
        if(*p->stack!=IO_GUARD)lab_fault();
        if(!p->finished)return;
    }
    // The remote I/O stack may still own a pointer into this session.
    if(!offload_ready(&p->pending))return;
    if(p->command){console_cancel(&p->cmd);p->command=0;}
    if(p->role==PRIMARY&&ws_remote_active()){
        offload_start(&p->pending,file_release,NULL);p->again=1;
        return;
    }
    if(!p->closing)p->closing=now+2000;
    // A client can send EOF and CHANNEL_CLOSE after receiving the status.
    // Account for those bytes before closing the TCP receive window.
    Stream *s=&p->stream;
    if(s->input&&s->pcb){
        tcp_recved(s->pcb,s->input->tot_len-s->offset);
        pbuf_free(s->input);s->input=NULL;s->offset=0;
    }
    if(s->pcb&&(s->pcb->unacked||s->pcb->unsent||(p->graceful&&!s->eof))&&now<p->closing){
        deadline(p->closing);return;
    }
    release_peer(p);
}
static int runnable(void){
    return server&&(server->peer[0].again||server->peer[1].again);
}
static void service_loop(void){
    int closing=0;
    while(!link_down){
        // progress caps the wait at one second. Only clients set absolute deadlines.
        received=0;next_check=UINT64_MAX;
        lab_transport(progress,&nic);
        if(server&&!closing){
            run_peer(server->peer);
            run_peer(server->peer+1);
        }
        Peer *owner=server?server->primary:NULL;
        int mode=lab_service(!closing&&owner&&!runnable());
        if(mode==1)run_peer(owner);
        lab_transport(NULL,NULL);
        if(mode<0)continue;
        int wake=closing;
        closing=mode==2;
        if(!closing)wake|=web_step()||runnable();
        uint64_t delay=progress(NULL);
        if(!received&&!wake&&!link_down&&delay)lab_wait(delay);
    }
}
static void keyed_service(const Byte *keys) __attribute__((noinline));
static void keyed_service(const Byte *keys){
    Server state={0};
    server=&state;
    memcpy(state.client,keys+32,32);
    if(crypto_sign_ed25519_seed_keypair(state.pub,state.host,keys))lab_fault();
    struct tcp_pcb *pcb=tcp_new();
    if(!pcb||tcp_bind(pcb,&nic.ip_addr,2222)!=ERR_OK)lab_fault();
    struct tcp_pcb *listener=tcp_listen_with_backlog(pcb,2);
    if(!listener)lab_fault();
    lab_listen();lab_display(0);tcp_accept(listener,accept_peer);
    service_loop();
    for(unsigned i=0;i<2;i++){
        Peer *p=state.peer+i;
        offload_drain(&p->pending);
        if(p->command)console_cancel(&p->cmd);
        detach(&p->stream,1);
    }
    tcp_close(listener);
    sodium_memzero(&state,sizeof state);
    server=NULL;
}
void console_run(uint32_t ip,const Byte *keys,const Byte *seed){
    memcpy(random_key,seed,sizeof random_key);nonce=0;
    link_down=0;
    ip4_addr_t address={.addr=lwip_htonl(ip)},mask={.addr=UINT32_MAX};
    if(!initialized){
        lwip_init();
        if(!netif_add(&nic,&address,&mask,NULL,NULL,interface_up,ip4_input))lab_fault();
        netif_set_default(&nic);
        initialized=1;
    }else netif_set_addr(&nic,&address,&mask,NULL);
    if(keys&&crypto_core_ed25519_is_valid_point(keys+32))keyed_service(keys);
    else service_loop();
    detach(&web.stream,1);web.phase=IDLE;
    while(tcp_active_pcbs)tcp_abort(tcp_active_pcbs);
    while(tcp_tw_pcbs)tcp_abort(tcp_tw_pcbs);
    sodium_memzero(random_key,sizeof random_key);
}
