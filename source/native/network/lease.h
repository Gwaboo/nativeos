// One step per frame or timeout. No waits inside a DHCP transaction.
// The address offered by the server is private until a matching ACK.
typedef struct {
    NetPhase phase;
    UINT64 deadline;
    unsigned attempt,cycle;
} Acquisition;
static void forget_lease(Acquisition *a){
    *a=(Acquisition){.phase=NET_LINK};
    xid=addr=server=lease=0;
}
static void dhcp_step(Acquisition *a,UINT64 now,UINTN size){
    if(a->phase==NET_LINK||(a->phase==NET_RETRY&&now>=a->deadline)){
        direct=(a->cycle++%2)==0;
        xid=(UINT32)now;
        addr=server=lease=0;
        a->phase=NET_OFFER;
        a->attempt=0;a->deadline=0;
    }else if(size&&a->phase==NET_OFFER&&dhcp(size,0)){
        a->phase=NET_ACK;
        a->attempt=0;a->deadline=0;
    }else if(size&&addr&&(a->phase==NET_ACK||a->phase==NET_RETRY)&&dhcp(size,1)){
        a->phase=NET_ONLINE;
        return;
    }
    if(now<a->deadline)return;
    if(a->attempt==3||!send(request(a->phase==NET_ACK))){
        a->phase=NET_RETRY;
        a->deadline=now+3*hz;
        return;
    }
    a->deadline=now+hz*(2u<<a->attempt++);
}
