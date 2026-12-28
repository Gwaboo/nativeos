// Private state provisioned on this Dell only. Never embed keys in the build.
static UINT8 console_keys[64];
static void *stack_top;
static int provisioned;
static UINT64 lease_start,paint;
static int marked;
static const UINT8 peer[6]={0xf4,0xe9,0xd4,0xc1,0xf8,0xe0};

static int read_keys(EFI_LOADED_IMAGE *loaded){
    if(!loaded)return 0;
    EFI_FILE_HANDLE root=LibOpenRoot(loaded->DeviceHandle),key=NULL;
    if(!root)return 0;
    EFI_STATUS s=root->Open(root,&key,L"\\EFI\\OptiPlexLab\\Console.key",EFI_FILE_MODE_READ,0);
    root->Close(root);
    if(EFI_ERROR(s))return 0;
    EFI_FILE_INFO *info=LibFileInfo(key);
    UINTN len=sizeof(console_keys);
    int ok=info && info->FileSize==len && !EFI_ERROR(key->Read(key,&len,console_keys)) && len==sizeof(console_keys);
    if(info)FreePool(info);
    key->Close(key);
    UINT8 empty[32]={0};
    return ok && !eq(console_keys,empty,32) && !eq(console_keys+32,empty,32);
}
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
UINT64 lab_time(void){return (ticks()-start_diag)/(hz/1000);}
void lab_stats(UINT32 *s){
    UINT32 a=1,b,c,d;
    __asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
    s[0]=addr;s[1]=b>>24;s[2]=sw;s[3]=sh;
    UINT8 link=R8(0x6c);
    s[4]=link&16?1000:(link&8?100:10);s[5]=acks;
    s[6]=frames;s[7]=sent;s[8]=dropped;s[9]=overflows;s[10]=icmp_out;
}
void lab_display(UINT32 event){
    if(event==0)line(6,"Online      SSH 2222     Key only");
    if(event==1)line(6,"Online      SSH 2222     lab connected");
    if(event==2||event==3){
        marked=event==2;
        line(7,marked?"***  DELL 3050  /  IDENTIFY  /  X570  ***":storage_label());
    }
}
void lab_fault(void) __attribute__((noreturn));
void lab_fault(void){stop("Console stopped. Power cycle for Windows.");}

// Process ARP, ping and counters even while waiting for SSH client input.
int lab_read(UINT8 *dst){
    if((ticks()-lease_start)/hz>=lease/2 || !(R8(0x6c)&2))return -1;
    if(ticks()-paint>=hz){report(3);counters();paint=ticks();}
    UINTN n=receive();
    if(!n){
        UINT64 t=ticks();while(ticks()-t<hz/10000)__asm__ volatile("pause");
        return 0;
    }
    observe(n);
    int len=ipv4(n,6);
    if(dst && len>=20 && len<=1480 && eq(rx,mac,6) && eq(rx+6,peer,6) &&
       get32(rx+30)==addr && be16(rx+36)==2222 && rx[26] && rx[26]<224){
        cp(dst,rx+14,len+20);
        return len+20;
    }
    UINTN ans=respond(n);
    if(ans && send(ans) && be16(tx+12)==0x0800)icmp_out++;
    return 0;
}
void lab_send(const UINT8 *ip,UINTN n){
    if(n<40||n>1500||ip[9]!=6||get32(ip+12)!=addr||be16(ip+20)!=2222)return;
    cp(tx,peer,6);cp(tx+6,mac,6);put16(tx+12,0x0800);
    cp(tx+14,ip,n);send(n+14);
}
extern void on_stack(UINT32 ip,const UINT8 *keys,const UINT64 *seed,void *top);
static void online_loop(void){
    UINT64 seed[4]={0};
    lease_start=paint=ticks();
    showip();report(3);counters();
    if(provisioned && stack_top && new_seed(seed)){
        on_stack(addr,console_keys,seed,stack_top);
        for(int i=0;i<4;i++)((volatile UINT64 *)seed)[i]=0;
    }
    if((ticks()-lease_start)/hz<lease/2 && (R8(0x6c)&2)){
        line(6,"SSH unavailable. Check key, stack and RDSEED.");
        while(lab_read(NULL)>=0){}
    }
    line(4,"");line(6,"");line(7,storage_label());marked=0;
}
