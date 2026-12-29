// Optional, explicit pre-handoff request. UEFI HTTP protocol ABI, x86-64.
// The firmware owns DNS, HTTPS, trust policy and timeouts of synchronous
// calls. This path never supplies code directly to an application loader.
#ifndef NATIVE_BOOT_CATALOGUE_H
#define NATIVE_BOOT_CATALOGUE_H
#include "../packages/source.h"
typedef struct {BOOLEAN automatic;UINT8 address[4],mask[4];UINT16 port;} NetPoint;
typedef struct {UINT32 version,ms;BOOLEAN ipv6;NetPoint *point;} NetConfig;
typedef struct {UINT32 method;CHAR16 *url;} NetGet;
typedef struct {char *name,*value;} NetField;
typedef struct {VOID *data;UINTN count;NetField *fields;UINTN size;VOID *body;} NetMessage;
typedef struct {EFI_EVENT event;EFI_STATUS status;NetMessage *msg;} NetToken;
typedef struct NetHttp NetHttp;
typedef EFI_STATUS (EFIAPI *NetSubmit)(NetHttp *,NetToken *);
struct NetHttp {
    VOID *get_mode;
    EFI_STATUS (EFIAPI *configure)(NetHttp *,NetConfig *);
    NetSubmit request,cancel,response;
    EFI_STATUS (EFIAPI *poll)(NetHttp *);
};
_Static_assert(sizeof(NetConfig)==24&&sizeof(NetPoint)==12&&sizeof(NetMessage)==40,"UEFI HTTP ABI");
typedef struct {
    NetToken token;
    EFI_EVENT waits[2];
    volatile unsigned done;
} NetSession;
static struct {unsigned requested,size;UINT8 bytes[STORE_LIMIT];} online_catalog;

static int net_field(const char *name,const char *lower){
    while(*name&&*lower){
        unsigned c=(unsigned char)*name++;
        if(c>='A'&&c<='Z')c+=32;
        if(c!=(unsigned char)*lower++)return 0;
    }
    return !*name&&!*lower;
}
static unsigned net_length(const NetMessage *msg){
    if(!msg->fields||msg->count>64)return 0;
    unsigned length=0;
    for(UINTN i=0;i<msg->count;i++){
        const char *key=msg->fields[i].name,*v=msg->fields[i].value;
        if(!key||!v||net_field(key,"transfer-encoding")||net_field(key,"content-encoding"))return 0;
        if(!net_field(key,"content-length"))continue;
        if(length||!*v)return 0;
        while(*v){
            if(*v<'0'||*v>'9')return 0;
            length=length*10+(*v++-'0');
            if(length>STORE_LIMIT)return 0;
        }
        if(length<=256)return 0;
    }
    return length;
}
static VOID EFIAPI net_done(EFI_EVENT event,VOID *context){
    (void)event;
    ((NetSession *)context)->done=1;
}
static int net_transfer(NetSession *s,NetHttp *http,NetSubmit op,NetMessage *msg){
    s->token.msg=msg;
    s->token.status=EFI_NOT_READY;
    s->done=0;
    if(BS->CheckEvent(s->waits[0])!=EFI_NOT_READY||EFI_ERROR(op(http,&s->token)))return 0;
    while(!s->done){
        UINTN index=0;
        if(EFI_ERROR(BS->WaitForEvent(2,s->waits,&index))||!index){
            http->cancel(http,&s->token);
            return 0;
        }
        if(!s->done){
            EFI_STATUS result=http->poll(http);
            if(!s->done&&EFI_ERROR(result)&&result!=EFI_NOT_READY){
                http->cancel(http,&s->token);
                return 0;
            }
        }
    }
    return s->token.status==EFI_SUCCESS;
}
static unsigned net_read(NetSession *s,NetHttp *http){
    NetGet get={0,L"https://" NATIVE_STORE_HOST NATIVE_STORE_PATH};
    NetField fields[]={{"Host",NATIVE_STORE_HOST},{"Connection","close"},{"Accept-Encoding","identity"}};
    NetMessage req={&get,3,fields,0,NULL};
    if(!net_transfer(s,http,http->request,&req))return 0;
    UINT32 status=0;
    unsigned total=STORE_LIMIT,used=0;
    // One header and bounded body continuations. A zero-byte first
    // response can contain just headers. Every continuation must advance.
    for(unsigned part=0;part<64;part++){
        NetMessage reply={part?NULL:&status,0,NULL,total-used,online_catalog.bytes+used};
        int ok=net_transfer(s,http,http->response,&reply);
        if(!part)total=ok&&status==3?net_length(&reply):0; // EFI HTTP_STATUS_200_OK
        else if(reply.count||!reply.size)ok=0;
        if(reply.fields)BS->FreePool(reply.fields);
        if(!ok||!total||reply.size>total-used)return 0;
        used+=(unsigned)reply.size;
        if(used==total)return used;
    }
    return 0;
}
static unsigned net_fetch(void){
    static EFI_GUID binding_id={0xbdc8e6af,0xd9bc,0x4379,{0xa7,0x2a,0xe0,0xc4,0xe7,0x5d,0xae,0x1c}};
    static EFI_GUID http_id={0x7a59b29b,0x910b,0x4171,{0x82,0x42,0xa8,0x5a,0x0d,0xf2,0x5b,0x5b}};
    EFI_SERVICE_BINDING *service=NULL;
    EFI_HANDLE child=NULL;
    NetHttp *http=NULL;
    if(EFI_ERROR(BS->LocateProtocol(&binding_id,NULL,(VOID**)&service))||
       EFI_ERROR(service->CreateChild(service,&child)))return 0;
    NetPoint point={.automatic=TRUE};
    NetConfig config={1,5000,FALSE,&point};
    NetSession session={0};
    unsigned size=0;
    if(!EFI_ERROR(BS->HandleProtocol(child,&http_id,(VOID**)&http))&&
       !EFI_ERROR(http->configure(http,&config))){
        if(!EFI_ERROR(BS->CreateEvent(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,net_done,&session,&session.token.event))&&
           !EFI_ERROR(BS->CreateEvent(EVT_TIMER,0,NULL,NULL,&session.waits[0]))&&
           !EFI_ERROR(BS->CreateEvent(EVT_TIMER,0,NULL,NULL,&session.waits[1]))&&
           !EFI_ERROR(BS->SetTimer(session.waits[0],TimerRelative,80000000))&&
           !EFI_ERROR(BS->SetTimer(session.waits[1],TimerPeriodic,100000)))
            size=net_read(&session,http);
        http->configure(http,NULL);
    }
    service->DestroyChild(service,child);
    if(session.token.event)BS->CloseEvent(session.token.event);
    for(int i=0;i<2;i++)if(session.waits[i])BS->CloseEvent(session.waits[i]);
    return size;
}
static void net_collect(void){
    online_catalog.requested=1;
    Print(L"   Checking GitHub Pages with firmware HTTPS...\r\n");
    online_catalog.size=net_fetch();
    if(!online_catalog.size)Print(L"   HTTPS unavailable. Continuing offline.\r\n");
}
#endif
