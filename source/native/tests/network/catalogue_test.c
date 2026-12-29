// Scripted UEFI HTTP binding, completion events and timers. No live network.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <efi.h>
#include <efilib.h>

enum {STORE_LIMIT=6656}; // packages/store.h, without the filesystem or signing dependencies
#include "boot/catalogue.h"

enum Mode {
    NORMAL, SHORT_BODY, NO_BINDING, NO_HTTP, NO_HTTPS, NO_TIMER, EXPIRED,
    TIMEOUT, ASYNC_ERROR, HEADERS_ONLY, EMPTY_CONTINUATION, EXTRA_HEADERS,
    TOO_MANY, TOO_LONG, REDIRECT, PARTIAL_STATUS, COMPRESSED, EVENT_ERROR, POLL_ERROR
};
static struct {
    enum Mode mode;
    unsigned child,configured,created,open,armed,requests,responses,cancels,polls;
    unsigned used,printed,allocations;
    unsigned char events[3],bytes[STORE_LIMIT];
    EFI_EVENT_NOTIFY signal;
    void *context;
    NetToken *pending;
} fw;
static NetHttp http;
static EFI_SERVICE_BINDING binding;
UINTN Print(const CHAR16 *format,...){
    assert(format&&*format);
    fw.printed++;
    return 0;
}
static EFI_STATUS EFIAPI locate(EFI_GUID *id,void *reg,void **out){
    const EFI_GUID expected={0xbdc8e6af,0xd9bc,0x4379,{0xa7,0x2a,0xe0,0xc4,0xe7,0x5d,0xae,0x1c}};
    assert(!memcmp(id,&expected,sizeof expected)&&!reg);
    if(fw.mode==NO_BINDING)return EFI_NOT_FOUND;
    *out=&binding;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI create_child(EFI_SERVICE_BINDING *self,EFI_HANDLE *child){
    assert(self==&binding&&!*child&&!fw.child);
    *child=&fw.child;
    fw.child=1;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI destroy_child(EFI_SERVICE_BINDING *self,EFI_HANDLE child){
    assert(self==&binding&&child==&fw.child&&fw.child&&!fw.configured&&!fw.pending);
    fw.child=0;
    return EFI_SUCCESS;
}
static EFI_SERVICE_BINDING binding={create_child,destroy_child};
static EFI_STATUS EFIAPI handle(EFI_HANDLE child,EFI_GUID *id,void **out){
    const EFI_GUID expected={0x7a59b29b,0x910b,0x4171,{0x82,0x42,0xa8,0x5a,0x0d,0xf2,0x5b,0x5b}};
    assert(child==&fw.child&&fw.child&&!memcmp(id,&expected,sizeof expected));
    if(fw.mode==NO_HTTP)return EFI_UNSUPPORTED;
    *out=&http;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI configure(NetHttp *self,NetConfig *config){
    assert(self==&http&&fw.child&&!fw.pending);
    if(config){
        assert(!fw.configured&&config->version==1&&!config->ipv6&&config->ms==5000);
        assert(config->point->automatic&&!config->point->port);
    }else assert(fw.configured);
    fw.configured=config!=NULL;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI create(UINT32 type,EFI_TPL tpl,EFI_EVENT_NOTIFY fn,void *ctx,EFI_EVENT *ev){
    assert(fw.created<3&&fw.configured);
    if(!fw.created){
        assert(type==EVT_NOTIFY_SIGNAL&&tpl==TPL_CALLBACK&&fn&&ctx);
        fw.signal=fn;
        fw.context=ctx;
    }else assert(type==EVT_TIMER&&!fn&&!ctx);
    fw.open|=1u<<fw.created;
    *ev=&fw.events[fw.created++];
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI close_event(EFI_EVENT ev){
    for(unsigned i=0;i<3;i++)if(ev==&fw.events[i]){
        assert((fw.open&(1u<<i))&&!fw.pending);
        fw.open&=~(1u<<i);
        return EFI_SUCCESS;
    }
    assert(0);
    return EFI_INVALID_PARAMETER;
}
static EFI_STATUS EFIAPI arm(EFI_EVENT ev,EFI_TIMER_DELAY mode,UINT64 due){
    assert(fw.armed<2&&ev==&fw.events[1+fw.armed]);
    if(!fw.armed)assert(mode==TimerRelative&&due==80000000);
    else assert(mode==TimerPeriodic&&due==100000);
    fw.armed++;
    return fw.mode==NO_TIMER&&fw.armed==2?EFI_OUT_OF_RESOURCES:EFI_SUCCESS;
}
static EFI_STATUS EFIAPI check(EFI_EVENT ev){
    assert(ev==&fw.events[1]&&fw.armed==2);
    if(fw.mode==EVENT_ERROR)return EFI_DEVICE_ERROR;
    return fw.mode==EXPIRED&&fw.requests?EFI_SUCCESS:EFI_NOT_READY;
}
static EFI_STATUS EFIAPI wait_event(UINTN count,EFI_EVENT *events,UINTN *index){
    assert(count==2&&events[0]==&fw.events[1]&&events[1]==&fw.events[2]&&fw.pending);
    *index=fw.mode==TIMEOUT&&fw.responses==2?0:1;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI release(void *headers){
    assert(headers&&fw.allocations);
    fw.allocations--;
    free(headers);
    return EFI_SUCCESS;
}
static EFI_BOOT_SERVICES services={
    .LocateProtocol=locate,.HandleProtocol=handle,.CreateEvent=create,.CloseEvent=close_event,
    .SetTimer=arm,.WaitForEvent=wait_event,.CheckEvent=check,.FreePool=release
};
EFI_BOOT_SERVICES *BS=&services;

static void complete(EFI_STATUS status){
    NetToken *token=fw.pending;
    fw.pending=NULL;
    token->status=status;
    fw.signal(token->event,fw.context);
}
static EFI_STATUS EFIAPI request(NetHttp *self,NetToken *token){
    static const CHAR16 url[]=L"https://terrafirma2026.github.io/nativeos/catalog/native.cat";
    assert(self==&http&&fw.configured&&!fw.requests&&!fw.pending&&fw.open==7);
    assert(token->status==EFI_NOT_READY&&token->event==&fw.events[0]);
    NetMessage *msg=token->msg;
    NetGet *get=msg->data;
    assert(!get->method&&!memcmp(get->url,url,sizeof url));
    assert(!msg->body&&!msg->size&&msg->count==3);
    NetField *f=msg->fields;
    assert(!strcmp(f[0].name,"Host")&&!strcmp(f[0].value,"terrafirma2026.github.io"));
    assert(!strcmp(f[1].name,"Connection")&&!strcmp(f[1].value,"close"));
    assert(!strcmp(f[2].name,"Accept-Encoding")&&!strcmp(f[2].value,"identity"));
    fw.requests++;
    if(fw.mode==NO_HTTPS)return EFI_UNSUPPORTED;
    fw.pending=token;
    complete(EFI_SUCCESS); // Firmware can signal before returning from Request.
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI response(NetHttp *self,NetToken *token){
    assert(self==&http&&fw.configured&&fw.requests==1&&!fw.pending&&fw.open==7);
    assert(token->status==EFI_NOT_READY&&token->event==&fw.events[0]);
    NetMessage *m=token->msg;
    assert(!m->count&&!m->fields&&!!m->data==!fw.responses);
    unsigned limit=fw.responses&&fw.mode==SHORT_BODY?911:STORE_LIMIT;
    assert(m->body==online_catalog.bytes+fw.used&&m->size==limit-fw.used);
    fw.pending=token;
    fw.responses++;
    return EFI_SUCCESS; // Completion requires WaitForEvent and Poll.
}
static EFI_STATUS EFIAPI poll_http(NetHttp *self){
    fw.polls++;
    assert(self==&http&&fw.pending&&fw.polls<=64);
    if(fw.mode==POLL_ERROR)return EFI_DEVICE_ERROR;
    if(fw.mode==SHORT_BODY&&fw.polls==1)return EFI_NOT_READY;
    NetMessage *m=fw.pending->msg;
    if(m->data||fw.mode==EXTRA_HEADERS){
        if(m->data)*(UINT32 *)m->data=fw.mode==REDIRECT?12:fw.mode==PARTIAL_STATUS?9:3;
        char *length=fw.mode==TOO_LONG?"257":fw.mode==SHORT_BODY?"911":"6656";
        NetField headers[]={{"ConTEnt-LeNGth",length},
                            {fw.mode==COMPRESSED?"Content-Encoding":"Server","gzip"}};
        m->count=2;
        m->fields=malloc(sizeof headers);
        assert(m->fields);
        fw.allocations++;
        memcpy(m->fields,headers,sizeof headers);
    }
    if(fw.mode==TOO_MANY)m->size=1;
    else if((fw.mode==HEADERS_ONLY&&fw.responses==1)||
            (fw.mode==EMPTY_CONTINUATION&&fw.responses==2))m->size=0;
    else if(m->size>733)m->size=733;
    memcpy(m->body,fw.bytes+fw.used,m->size);
    fw.used+=m->size;
    complete(fw.mode==ASYNC_ERROR?EFI_DEVICE_ERROR:EFI_SUCCESS);
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI cancel(NetHttp *self,NetToken *token){
    assert(self==&http&&token==fw.pending&&!fw.cancels);
    fw.cancels++;
    complete(EFI_ABORTED);
    return EFI_SUCCESS;
}
static NetHttp http={NULL,configure,request,cancel,response,poll_http};

static void run(enum Mode mode,unsigned size,unsigned requests,unsigned responses){
    memset(&fw,0,sizeof fw);
    fw.mode=mode;
    for(unsigned i=0;i<STORE_LIMIT;i++)fw.bytes[i]=(i*31u)^(i>>8);
    memset(online_catalog.bytes,0,sizeof online_catalog.bytes);
    online_catalog.requested=0;
    online_catalog.size=123; // A failed attempt must clear any previous length.
    net_collect();
    assert(online_catalog.requested&&online_catalog.size==size&&fw.printed==(size?1:2));
    assert(!memcmp(online_catalog.bytes,fw.bytes,size));
    assert(fw.requests==requests&&fw.responses==responses&&fw.cancels==(mode==TIMEOUT||mode==POLL_ERROR));
    assert(!fw.child&&!fw.configured&&!fw.open&&!fw.pending&&!fw.allocations);
}
static void lengths(void){
    NetField fields[]={{"content-length","257"},{"CONTENT-LENGTH","257"}};
    NetMessage m={.fields=fields,.count=1};
    assert(net_length(&m)==257);
    char *invalid[]={NULL,"","0","256","6657","-257"," 257","257 ","257,257","4294967553"};
    for(unsigned i=0;i<sizeof invalid/sizeof *invalid;i++){
        fields[0].value=invalid[i];
        assert(!net_length(&m));
    }
    fields[0].value="257";
    m.count=2;
    assert(!net_length(&m));
    fields[1]=(NetField){"tRaNsFer-EnCoDiNg","chunked"};
    assert(!net_length(&m));
    fields[1]=(NetField){NULL,"257"};
    assert(!net_length(&m));
    fields[0].name="Content-Length-Other";
    m.count=1;
    assert(!net_length(&m));
    NetField many[65]={{"Content-Length","257"}};
    for(unsigned i=1;i<65;i++)many[i]=(NetField){"Server","test"};
    m.fields=many;
    m.count=64;
    assert(net_length(&m)==257);
    m.count=65;
    assert(!net_length(&m));
    m.count=1;
    m.fields=NULL;
    assert(!net_length(&m));
}
int main(void){
    lengths();
    run(NORMAL,STORE_LIMIT,1,10);
    run(SHORT_BODY,911,1,2);
    run(HEADERS_ONLY,STORE_LIMIT,1,11);
    run(NO_BINDING,0,0,0);
    run(NO_HTTP,0,0,0);
    run(NO_HTTPS,0,1,0);
    run(NO_TIMER,0,0,0);
    run(EXPIRED,0,1,0);
    run(EVENT_ERROR,0,0,0);
    run(POLL_ERROR,0,1,1);
    run(TIMEOUT,0,1,2);
    run(ASYNC_ERROR,0,1,1);
    run(EMPTY_CONTINUATION,0,1,2);
    run(EXTRA_HEADERS,0,1,2);
    run(TOO_MANY,0,1,64);
    run(TOO_LONG,0,1,1);
    run(REDIRECT,0,1,1);
    run(PARTIAL_STATUS,0,1,1);
    run(COMPRESSED,0,1,1);
    puts("PASS UEFI catalogue HTTPS, bounded fragments, header policy, timeout cancellation and cleanup");
}
