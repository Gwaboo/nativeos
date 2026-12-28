// The IP-only TCP stack has one socket. Remember the Ethernet return hop
// only when the stack accepts a SYN and emits its matching SYN-ACK. SSH
// validates the key independently. Unrelated packets cannot change the hop.
typedef struct {UINT32 ip;UINT16 port;UINT8 hop[6];} TcpPath;
static TcpPath established_path,candidate_path;
void lab_listen(void){
    established_path=(TcpPath){0};
    candidate_path=(TcpPath){0};
}
static int tcp_input(UINTN n,UINT8 *dst){
    int len=ipv4(n,6);
    if(len<20||len>1480||!eq(rx,mac,6)||get32(rx+30)!=addr||
       be16(rx+36)!=2222||!rx[26]||rx[26]>=224)return 0;
    if(!established_path.port&&(rx[47]&0x17)==2){
        candidate_path.ip=get32(rx+26);
        candidate_path.port=be16(rx+34);
        cp(candidate_path.hop,rx+6,6);
    }
    cp(dst,rx+14,len+20);
    return len+20;
}
static int tcp_output(const UINT8 *ip,UINTN n){
    if(n<40||n>1500||ip[0]!=0x45||ip[9]!=6||get32(ip+12)!=addr||
       be16(ip+20)!=2222||!be16(ip+22))return 0;
    if(!established_path.port&&(ip[33]&0x17)==0x12&&
       candidate_path.ip==get32(ip+16)&&candidate_path.port==be16(ip+22))
        established_path=candidate_path;
    if(established_path.ip!=get32(ip+16)||established_path.port!=be16(ip+22))return 0;
    cp(tx,established_path.hop,6);cp(tx+6,mac,6);put16(tx+12,0x0800);
    cp(tx+14,ip,n);
    return 1;
}
