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
void lab_drop_path(uint32_t,uint16_t);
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
    uint64_t now=lab_time(),ms=sys_timeouts_sleeptime();
    if(ms>1000)ms=1000;
    if(next_check<=now)return 0;
    if(ms>next_check-now)ms=next_check-now;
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

// Minimal static HTTP/1.1 server for the single-core comparison.
static const char http_header[] =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: application/octet-stream\r\n"
    "Content-Length: 1024\r\n"
    "Connection: close\r\n"
    "\r\n";
static Byte http_body[1024];
static int http_body_ready;
#define HTTP_CONNS 24
typedef struct {
    struct tcp_pcb *pcb;
    Byte req[512];
    unsigned req_len, hdr_sent, body_sent;
    uint32_t remote_ip;
    uint16_t remote_port;
    int responding, active, closing, peer_closed;
    uint64_t close_end;
} HttpConn;
static HttpConn http_conns[HTTP_CONNS];
static struct tcp_pcb *http_listener;
static void http_release(HttpConn *c, int abort_pcb){
    struct tcp_pcb *pcb=c->pcb;
    uint32_t rip=c->remote_ip;uint16_t rport=c->remote_port;
    c->pcb=NULL;c->active=0;
    if(pcb){
        tcp_arg(pcb,NULL);tcp_recv(pcb,NULL);tcp_err(pcb,NULL);
        if(abort_pcb)tcp_abort(pcb);
    }
    if(rip&&rport)lab_drop_path(rip,rport);
}
static void http_err(void *arg,err_t err){
    (void)err;
    HttpConn *c=arg;
    uint32_t rip=c->remote_ip;uint16_t rport=c->remote_port;
    c->pcb=NULL;c->active=0;
    if(rip&&rport)lab_drop_path(rip,rport);
}
static err_t http_recv(void *arg,struct tcp_pcb *pcb,struct pbuf *p,err_t err){
    HttpConn *c=arg;
    if(!p){
        c->peer_closed=1;
        return ERR_OK;
    }
    if(err!=ERR_OK){pbuf_free(p);return err;}
    if(!c->closing&&c->req_len<sizeof c->req){
        unsigned room=sizeof c->req-c->req_len;
        unsigned n=p->tot_len<room?p->tot_len:room;
        pbuf_copy_partial(p,c->req+c->req_len,n,0);
        c->req_len+=n;
        for(unsigned i=0;i+3<c->req_len;i++){
            if(c->req[i]=='\r'&&c->req[i+1]=='\n'&&c->req[i+2]=='\r'&&c->req[i+3]=='\n'){
                c->responding=1;
                break;
            }
        }
        if(c->req_len==sizeof c->req)c->responding=1;
    }
    tcp_recved(pcb,p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}
static err_t http_accept(void *arg,struct tcp_pcb *pcb,err_t err){
    (void)arg;
    if(!pcb||err!=ERR_OK)return ERR_VAL;
    for(unsigned i=0;i<HTTP_CONNS;i++){
        HttpConn *c=&http_conns[i];
        if(c->active)continue;
        memset(c,0,sizeof *c);
        c->active=1;c->pcb=pcb;
        c->remote_ip=lwip_ntohl(pcb->remote_ip.addr);c->remote_port=pcb->remote_port;
        tcp_arg(pcb,c);tcp_recv(pcb,http_recv);tcp_err(pcb,http_err);
        tcp_nagle_disable(pcb);
        tcp_accepted(http_listener);
        return ERR_OK;
    }
    tcp_abort(pcb);
    return ERR_ABRT;
}
static int http_step(void){
    if(!http_body_ready){memset(http_body,'A',sizeof http_body);http_body_ready=1;}
    int work=0;
    for(unsigned i=0;i<HTTP_CONNS;i++){
        HttpConn *c=&http_conns[i];
        if(!c->active||!c->pcb)continue;
        if(c->peer_closed){
            http_release(c,0);
            work=1;
            continue;
        }
        if(c->closing){
            if(lab_time()>=c->close_end){
                http_release(c,1);
                work=1;
            }
            continue;
        }
        if(!c->responding)continue;
        struct tcp_pcb *pcb=c->pcb;
        while(c->hdr_sent<sizeof http_header-1){
            unsigned left=(sizeof http_header-1)-c->hdr_sent;
            unsigned room=tcp_sndbuf(pcb);
            if(!room)break;
            unsigned n=left<room?left:room;
            err_t e=tcp_write(pcb,http_header+c->hdr_sent,n,TCP_WRITE_FLAG_COPY);
            if(e==ERR_MEM)break;
            if(e!=ERR_OK){http_release(c,1);break;}
            c->hdr_sent+=n;work=1;
        }
        if(!c->pcb)continue;
        while(c->body_sent<sizeof http_body){
            unsigned left=sizeof http_body-c->body_sent;
            unsigned room=tcp_sndbuf(pcb);
            if(!room)break;
            unsigned n=left<room?left:room;
            err_t e=tcp_write(pcb,http_body+c->body_sent,n,TCP_WRITE_FLAG_COPY);
            if(e==ERR_MEM)break;
            if(e!=ERR_OK){http_release(c,1);break;}
            c->body_sent+=n;work=1;
        }
        if(!c->pcb)continue;
        tcp_output(pcb);
        if(c->hdr_sent==sizeof http_header-1&&c->body_sent==sizeof http_body){
            if(tcp_close(pcb)==ERR_OK){
                c->closing=1;c->close_end=lab_time()+2000;
            }else http_release(c,1);
            work=1;
        }
    }
    return work;
}
static void http_start(void){
    memset(http_conns,0,sizeof http_conns);
    struct tcp_pcb *pcb=tcp_new();
    if(!pcb)return;
    if(tcp_bind(pcb,&nic.ip_addr,80)!=ERR_OK){tcp_close(pcb);return;}
    struct tcp_pcb *l=tcp_listen_with_backlog(pcb,16);
    if(!l){tcp_close(pcb);return;}
    http_listener=l;
    lab_listen();
    tcp_accept(http_listener,http_accept);
}

static void service_loop(void){
    int closing=0;
    while(!link_down){
        received=0;next_check=lab_time()+1000;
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
        if(!closing){wake|=web_step();wake|=http_step();wake|=runnable();}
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
    else { http_start(); service_loop(); }
    if(http_listener){tcp_accept(http_listener,NULL);tcp_close(http_listener);http_listener=NULL;}
    for(unsigned i=0;i<HTTP_CONNS;i++)if(http_conns[i].active)http_release(&http_conns[i],1);
    detach(&web.stream,1);web.phase=IDLE;
    while(tcp_active_pcbs)tcp_abort(tcp_active_pcbs);
    while(tcp_tw_pcbs)tcp_abort(tcp_tw_pcbs);
    sodium_memzero(random_key,sizeof random_key);
}
