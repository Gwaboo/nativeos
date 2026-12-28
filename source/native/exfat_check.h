// Read-only exFAT allocation audit. Clear each reference in a RAM copy
// of the allocation bitmap. An incomplete traversal never reports orphans.
extern void *nt_pages(unsigned);
extern void nt_release(void *);
typedef struct {
    FATFS *fs;
    unsigned disk,reads,fat_sector,system,files,claimed;
    uint8_t *map,fat[512];
} Audit;
static int audit_read(Audit *a,uint32_t lba,uint8_t *buf){
    return ++a->reads<=65536&&slice_io(a->disk,0,lba,1,buf);
}
static int audit_link(Audit *a,unsigned c,unsigned *next){
    if(c<2||c>=a->fs->n_fatent||c/128>=a->fs->fsize)return 0;
    unsigned s=a->fs->fatbase+c/128;
    if(s!=a->fat_sector){
        if(!audit_read(a,s,a->fat))return 0;
        a->fat_sector=s;
    }
    *next=le32u(a->fat+4*(c%128));
    return 1;
}
static int audit_chain(Audit *a,unsigned c,uint64_t bytes,unsigned contiguous,int depth){
    FATFS *v=a->fs;
    unsigned unit=v->csize*512,remaining=0,dir=0,end=0,stream=0;
    uint16_t sum=0,expected=0;
    uint8_t info[32]={0};
    if(depth>32||bytes>(uint64_t)(v->n_fatent-2)*unit)return 0;
    if(depth&&bytes==0)return !c&&depth<0;
    if(depth>0&&bytes%unit)return 0;
    unsigned clusters=(bytes+unit-1)/unit;
    for(;;){
        if(c<2||c>=v->n_fatent)return 0;
        unsigned bit=c-2;
        if(!(a->map[bit/8]&(1u<<(bit%8))))return 0;
        a->map[bit/8]&=~(1u<<(bit%8));a->claimed++;
        if(depth>=0)for(unsigned k=0;k<v->csize&&!end;k++){
            uint8_t page[512];
            if(!audit_read(a,v->database+bit*v->csize+k,page))return 0;
            for(unsigned j=0;j<512;j+=32){
                uint8_t *p=page+j;
                if(!remaining){
                    if(!*p){end=1;break;}
                    if(!(*p&128))continue;
                    if(*p==0x83||*p==0xa0)continue; // Label or GUID
                    if(*p==0x81||*p==0x82){
                        unsigned kind=*p&3;
                        if(depth||(a->system&kind)||!le64u(p+24))return 0;
                        if(kind==1&&(p[1]||le64u(p+24)!=(v->n_fatent-2+7)/8))return 0;
                        if(!audit_chain(a,le32u(p+20),le64u(p+24),0,-1))return 0;
                        a->system|=kind;continue;
                    }
                    if(*p!=0x85||p[1]<2||p[1]>18)return 0;
                    remaining=1+p[1];stream=0;dir=p[4]&16;
                    expected=le32u(p)>>16;sum=0;
                }else if(!stream){
                    if(p[0]!=0xc0||!(p[1]&1)||!p[3]||remaining!=1+(p[3]+14u)/15||
                       le64u(p+8)>le64u(p+24))return 0;
                    memcpy(info,p,32);stream=1;
                }else if(*p!=0xc1)return 0;
                for(unsigned b=0;b<32;b++){
                    if(*p==0x85&&(b==2||b==3))continue;
                    sum=(uint16_t)(((sum>>1)|(sum<<15))+p[b]);
                }
                if(!--remaining){
                    if(sum!=expected||!stream)return 0;
                    a->files++;
                    if(!audit_chain(a,le32u(info+20),le64u(info+24),info[1]&2,dir?depth+1:-1))return 0;
                }
            }
        }
        unsigned next;
        if(contiguous)next=c+1;
        else if(!audit_link(a,c,&next))return 0;
        if(!depth){
            if(next==UINT32_MAX)break;
        }else if(!--clusters){
            if(!contiguous&&next!=UINT32_MAX)return 0;
            break;
        }
        c=next;
    }
    return !remaining;
}
int ws_audit(unsigned i,unsigned *out){
    if(i>=USB_MOUNTS||!usb_ready[i]||media[i].nt||media[i].dirty||
       (fh&&fp==i+2)||(dh&&!rootdir&&dp==i+2))return 0;
    FATFS *v=usb_fs+i;
    if(v->fs_type!=FS_EXFAT||v->n_fatent<3||v->n_fatent>134217730||v->wflag)return 0;
    unsigned bits=v->n_fatent-2,sectors=(bits+4095)/4096;
    Audit a={.fs=v,.disk=i,.map=nt_pages((sectors+7)/8),.fat_sector=UINT32_MAX};
    if(!a.map)return 0;
    int ok=slice_io(i,0,v->bitbase,sectors,a.map);
    unsigned first=0;
    if(ok){
        for(unsigned b=0;b<bits;b++)if(!(a.map[b/8]&(1u<<(b%8)))){first=b+2;break;}
        ok=audit_chain(&a,v->dirbase,0,0,0)&&a.system==3;
    }
    unsigned count=0,lost=0,link=0;
    if(ok)for(unsigned b=0;b<bits;b++)if(a.map[b/8]&(1u<<(b%8))){
        if(!lost)lost=b+2;
        count++;
    }
    if(ok&&count)ok=audit_link(&a,lost,&link);
    nt_release(a.map);
    out[0]=a.files;out[1]=a.claimed;out[2]=count;out[3]=lost;out[4]=link;
    out[5]=first;out[6]=v->csize*512;out[7]=a.reads;
    return ok;
}
