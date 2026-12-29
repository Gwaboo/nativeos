// The active outbound socket has its own next hop. It never learns from
// the SSH reply cache and a lease change destroys the route.
typedef struct {
    UINT32 target,hop;
    UINT16 port,dns_port;
    UINT8 hw[6],ready,attempt;
    UINT64 retry;
} WebRoute;
static unsigned web_online;
static enum { WEB_IDLE,WEB_PENDING,WEB_ACTIVE,WEB_READY } web_state;
static WebRoute outbound;
static int web_unicast(UINT32 ip){
    return ip&&ip!=wired.addr&&ip>>24&&ip>>24!=127&&ip>>24<224;
}
static int web_network(void){
    UINT32 h=~wired.route.mask;
    return wired.route.mask&&!(h&(h+1))&&web_unicast(wired.route.dns);
}
int lab_web_route(UINT32 target,UINT16 port){
    if(!web_unicast(target)||!web_network())return -1;
    UINT32 mask=wired.route.mask,local=(target^wired.addr)&mask;
    UINT32 hop=local?wired.route.gateway:target;
    if(!web_unicast(hop)||((hop^wired.addr)&mask)||(hop|mask)==0xffffffffu)return -1;
    if(hop!=outbound.hop)outbound=(WebRoute){.hop=hop};
    outbound.target=target;
    outbound.port=port;
    if(outbound.ready)return 1;
    UINT64 now=ticks();
    if(outbound.attempt&&tick_before(now,outbound.retry))return 0;
    if(outbound.attempt>=3)return -1;
    UINT8 *pkt=tx_buffer();
    if(!pkt)return 0;
    cp(pkt,broadcast,6);cp(pkt+6,mac,6);
    put16(pkt+12,0x806);put16(pkt+14,1);put16(pkt+16,0x800);
    put16(pkt+18,0x604);put16(pkt+20,1);cp(pkt+22,mac,6);
    put32(pkt+28,wired.addr);zero(pkt+32,6);put32(pkt+38,hop);
    if(send(42)){outbound.retry=now+hz;outbound.attempt++;}
    return 0;
}
static int web_input(const UINT8 *p,UINTN n){
    if(!outbound.hop||n<42||!eq(p,mac,6))return 0;
    if(!outbound.ready){
        if(be16(p+12)==0x806&&be16(p+14)==1&&be16(p+16)==0x800&&
           be16(p+18)==0x604&&be16(p+20)==2&&get32(p+28)==outbound.hop&&
           get32(p+38)==wired.addr&&eq(p+32,mac,6)&&eq(p+22,p+6,6)&&!(p[6]&1)&&!eq(p+6,mac,6)){
            cp(outbound.hw,p+6,6);outbound.ready=1;
        }
        return 0;
    }
    // The outbound neighbor need not be the inbound router (proxy ARP
    // and asymmetric routing). Match the destination MAC and exact flow.
    if((p[6]&1)||eq(p+6,mac,6)||get32(p+26)!=outbound.target||get32(p+30)!=wired.addr)return 0;
    int tcp=outbound.port!=0;
    int len=ipv4(p,n,tcp?6:17);
    if(len<(tcp?20:8)||len>1480||be16(p+34)!=(tcp?443:53)||
       be16(p+36)!=(tcp?outbound.port:outbound.dns_port))return 0;
    return len+20;
}
static int web_output(UINT8 *p,UINTN n){
    int tcp=outbound.port!=0;
    if(!outbound.ready||n<(tcp?40:28)||n>1500||p[14]!=0x45||p[23]!=(tcp?6:17)||
       get32(p+26)!=wired.addr||get32(p+30)!=outbound.target||be16(p+36)!=(tcp?443:53))return 0;
    if(tcp&&be16(p+34)!=outbound.port)return 0;
    if(!tcp)outbound.dns_port=be16(p+34);
    cp(p,outbound.hw,6);cp(p+6,mac,6);put16(p+12,0x800);
    return 1;
}
