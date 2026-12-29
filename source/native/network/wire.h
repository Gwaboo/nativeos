static UINT16 be16(const UINT8 *s) { return ((UINT16)s[0]<<8)|s[1]; }
static void put16(UINT8 *s,UINT16 x) { s[0]=x>>8; s[1]=x; }
static UINT16 checksum_fold(UINT32 sum){
    sum=(sum&65535)+(sum>>16);
    return (UINT16)~((sum&65535)+(sum>>16));
}
static UINT16 checksum(const UINT8 *s,UINTN n,UINT32 sum) {
    while (n>=2) { sum+=be16(s); s+=2; n-=2; }
    if (n) sum+=s[0]<<8;
    return checksum_fold(sum);
}
static UINT8 mac[6]; // Populated from the selected controller.
static void cp(UINT8 *d,const UINT8 *s,UINTN n){while(n--)*d++=*s++;}
static int eq(const UINT8 *a,const UINT8 *b,UINTN n){while(n--)if(*a++!=*b++)return 0;return 1;}
static void zero(UINT8 *p,UINTN n){while(n--)*p++=0;}
static void put32(UINT8 *s,UINT32 v){ put16(s,v>>16);put16(s+2,v); }
static UINT32 get32(const UINT8 *s){return ((UINT32)be16(s)<<16)|be16(s+2);}
static UINT8 direct;
static UINT32 xid,addr,server,lease;
typedef struct {UINT32 mask,gateway,dns;} LeaseRoute;
static LeaseRoute wired_route;
static const UINT8 broadcast[6]={255,255,255,255,255,255};
// Independent clients share packet formatting and validation, never leases.
typedef struct {UINT32 xid,addr,server,lease;} IPv4Lease;
static UINTN lease_request(UINT8 *tx,int selecting,const UINT8 *mac,UINT8 direct,IPv4Lease state){
    UINT32 xid=state.xid,addr=state.addr,server=state.server;
    zero(tx,342);
    cp(tx,broadcast,6); cp(tx+6,mac,6); put16(tx+12,0x0800);
    UINT8 *ip=tx+14,*udp=tx+34,*b=tx+42;
    ip[0]=0x45; put16(ip+2,328);ip[8]=64;ip[9]=17;
    cp(ip+16,broadcast,4);put16(ip+10,checksum(ip,20,0));
    put16(udp,68); put16(udp+2,67); put16(udp+4,308);
    b[0]=1;b[1]=1;b[2]=6;b[10]=direct?0:128;
    put32(b+4,xid);cp(b+28,mac,6);
    put32(b+236,0x63825363);
    UINT8 *o=b+240;
    *o++=53;*o++=1;*o++=selecting?3:1;
    *o++=61;*o++=7;*o++=1;cp(o,mac,6);o+=6;
    if(selecting){
        *o++=50;*o++=4;put32(o,addr);o+=4;
        *o++=54;*o++=4;put32(o,server);o+=4;
    }
    *o++=55;*o++=4;*o++=1;*o++=3;*o++=6;*o++=51;*o=255;
    return 342;
}
static UINTN request(UINT8 *tx,int selecting){
    return lease_request(tx,selecting,mac,direct,(IPv4Lease){xid,addr,server,lease});
}
static int ipv4(const UINT8 *rx,UINTN n,UINT8 protocol){
    const UINT8 *ip=rx+14;
    if(n<34||be16(rx+12)!=0x0800||ip[0]!=0x45||ip[9]!=protocol||
       (be16(ip+6)&0x3fff)||checksum(ip,20,0))return 0;
    UINTN len=be16(ip+2);
    return len>=20 && len+14<=n?(int)len-20:0;
}
static int lease_route_reply(const UINT8 *rx,UINTN n,int selecting,const UINT8 *mac,IPv4Lease *state,LeaseRoute *out){
    LeaseRoute route={0};
    UINT32 xid=state->xid,addr=state->addr,server=state->server;
    int ul=ipv4(rx,n,17);
    const UINT8 *udp=rx+34,*b=rx+42;
    if(ul<248 || be16(udp)!=67 || be16(udp+2)!=68 || be16(udp+4)!=ul ||
       (be16(udp+6) && checksum(udp,ul,17+ul+be16(rx+26)+be16(rx+28)+be16(rx+30)+be16(rx+32))) ||
       b[0]!=2||b[1]!=1||b[2]!=6||get32(b+4)!=xid||!eq(b+28,mac,6)||
       get32(b+236)!=0x63825363)return 0;
    UINT32 ip=get32(b+16),sid=0,ttl=0;
    UINT8 type=0;
    for(int i=240;i<ul-8;){
        UINT8 t=b[i++];
        if(!t)continue;
        if(t==255)break;
        if(i>=ul-8)return 0;
        int count=b[i++];
        if(i+count>ul-8)return 0;
        if(t==53 && count==1)type=b[i];
        if(t==54 && count==4)sid=get32(b+i);
        if(t==51 && count==4)ttl=get32(b+i);
        if(t==1&&count==4)route.mask=get32(b+i);
        if(t==3&&count>=4&&!(count%4))route.gateway=get32(b+i);
        if(t==6&&count>=4&&!(count%4))route.dns=get32(b+i);
        i+=count;
    }
    if(!sid||!b[16]||b[16]>=224||b[16]==127)return 0;
    if(!selecting && type==2){state->server=sid;state->addr=ip;return 1;}
    if(selecting && type==5 && addr==ip && sid==server && ttl>=10){
        state->server=sid;state->lease=ttl;
        if(out)*out=route;
        return 1;
    }
    return 0;
}
static inline int lease_reply(const UINT8 *rx,UINTN n,int selecting,const UINT8 *mac,IPv4Lease *state){
    return lease_route_reply(rx,n,selecting,mac,state,0);
}
static int dhcp(const UINT8 *rx,UINTN n,int selecting){
    IPv4Lease state={xid,addr,server,lease};
    if(!lease_route_reply(rx,n,selecting,mac,&state,&wired_route))return 0;
    server=state.server;addr=state.addr;lease=state.lease;return 1;
}
// Only answer ARP for this lease and unicast ICMP echo. No command handler.
static UINTN lease_respond(UINT8 *rx,UINTN n,const UINT8 *mac,UINT32 addr){
    if(n<42 || n>1514 || (rx[6]&1) || eq(rx+6,mac,6))return 0;
    if(be16(rx+12)==0x806 && be16(rx+14)==1 && be16(rx+16)==0x800 &&
       be16(rx+18)==0x604 && be16(rx+20)==1 && get32(rx+38)==addr && eq(rx+6,rx+22,6)){
        cp(rx,rx+6,6);cp(rx+6,mac,6);put16(rx+20,2);
        cp(rx+32,rx+22,10);
        cp(rx+22,mac,6);put32(rx+28,addr);
        return 42;
    }
    int len=ipv4(rx,n,1);
    if(len<8||!eq(rx,mac,6)||get32(rx+30)!=addr||!rx[26]||rx[26]>=224||
        be16(rx+34)!=0x800)return 0;
    // Echo reply type, code and checksum start at zero. Sum the remaining
    // bytes once and reuse that sum to validate the untouched request.
    UINT16 reply=checksum(rx+38,len-4,0);
    if(checksum_fold((UINT16)~reply+0x800u+be16(rx+36)))return 0;
    // Swapping addresses preserves the IPv4 sum. Only TTL changes (RFC 1624).
    UINT16 ip=checksum_fold((UINT16)~be16(rx+24)+(UINT16)~be16(rx+22)+0x4001u);
    cp(rx,rx+6,6);cp(rx+6,mac,6);
    cp(rx+30,rx+26,4);put32(rx+26,addr);rx[22]=64;
    put16(rx+24,ip);
    rx[34]=0;put16(rx+36,reply);
    return 34+len;
}
static UINTN respond(UINT8 *rx,UINTN n){
    return lease_respond(rx,n,mac,addr);
}
