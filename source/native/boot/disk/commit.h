// No installer writes are possible until a caller has reviewed a complete
// DiskPlan and explicitly requested disk_apply(). The driver must reject a
// changed media ID on every read, write and flush, including during undo.
static int dp_blank(DiskPlan *p,const DiskIO *io){
    for(uint64_t at=0;at<io->blocks;){
        unsigned n=io->blocks-at<DP_BATCH?(unsigned)(io->blocks-at):DP_BATCH;
        if(!dp_read(io,at,n,p->scratch)||!dp_zero(p->scratch,n*512))return 0;
        at+=n;
    }
    return 1;
}
static int dp_map_same(DiskPlan *p,const DiskIO *io,const DiskMap *m){
    return dp_same(p,io,0,1,m->mbr)&&dp_same(p,io,1,1,m->header[0])&&
           dp_same(p,io,2,DP_TABLE,m->entries)&&
           dp_same(p,io,p->blocks-33,DP_TABLE,m->entries)&&
           dp_same(p,io,p->blocks-1,1,m->header[1]);
}
static int dp_verify(DiskPlan *p,const DiskIO *io,int saved){
    if(!dp_map_same(p,io,saved?&p->after:&p->before))return 0;
    if(!p->shrink)return 1;
    DiskFat f;
    return dp_fat(p,io,p->old_first,saved?p->new_count:p->old_count,&f)&&
        same_bytes((const uint8_t *)&f,(const uint8_t *)(saved?&p->reduced:&p->original),sizeof f);
}
static void dp_init(DiskPlan *p,const uint8_t disk_guid[16]){
    DiskMap *m=&p->after;
    uint8_t *a=m->mbr+446;
    a[2]=2;a[4]=0xee;a[5]=a[6]=a[7]=255; // Protective MBR, start CHS 0:0:2.
    dp_put32(a+8,1);
    dp_put32(a+12,p->blocks-1>UINT32_MAX?UINT32_MAX:(uint32_t)(p->blocks-1));
    m->mbr[510]=0x55;m->mbr[511]=0xaa;
    for(unsigned i=0;i<2;i++){
        uint8_t *h=m->header[i];
        __builtin_memcpy(h,"EFI PART",8);
        dp_put32(h+8,0x10000);dp_put32(h+12,92);
        dp_put64(h+24,i?p->blocks-1:1);dp_put64(h+32,i?1:p->blocks-1);
        dp_put64(h+40,34);dp_put64(h+48,p->blocks-34);
        __builtin_memcpy(h+56,disk_guid,16);
        dp_put64(h+72,i?p->blocks-33:2);
        dp_put32(h+80,DP_ENTRIES);dp_put32(h+84,128);
    }
}
static const char *disk_select(DiskPlan *p,const DiskIO *io,unsigned index,uint64_t sectors,
                               const uint8_t guid[16],const uint8_t disk_guid[16]){
    // A failed new choice cannot commit an old one, even on a changed disk.
    if(p&&p->phase==DP_SELECTED)p->phase=DP_SCANNED;
    if(!p||!io||!io->read||p->blocks!=io->blocks||
       p->phase!=DP_SCANNED||p->seal!=dp_seal(p))
        return "Disk changed. Refresh and select again.";
    if(index>=p->slots||sectors<DP_MIN||sectors>p->slot[index].count||sectors%DP_ALIGN)
        return "Select a whole MiB within the displayed range.";
    const DiskGap *gap=p->slot+index;
    const uint8_t *id=p->blank?disk_guid:p->before.header[0]+56;
    if(!id||!guid||dp_zero(id,16)||dp_zero(guid,16)||same_bytes(id,guid,16))
        return "Invalid disk or partition ID.";
    for(unsigned i=0;i<DP_ENTRIES;i++)
        if(same_bytes(p->before.entries+i*128+16,guid,16))return "Duplicate partition ID.";
    if(!dp_map_same(p,io,&p->before))return "Partition map changed. Refresh and select again.";
    if(p->blank&&!dp_blank(p,io))return "Disk is unreadable or contains data. No changes made.";
    DiskFat f;
    uint64_t start=gap->first,base=0,count=0;
    if(gap->shrink){
        const uint8_t *e=p->before.entries+(gap->shrink-1)*128;
        base=u64le(e+32);count=u64le(e+40)+1-base;
        start=dp_down(base+count)-sectors;
        if(!dp_fat(p,io,base,count,&f)||dp_crc(&f,sizeof f)!=gap->proof||
           start<base+dp_minimum(&f))return "FAT32 allocation changed. Refresh and select again.";
    }
    p->first=start;p->count=sectors;p->shrink=gap->shrink;
    p->old_first=base;p->old_count=count;p->new_count=gap->shrink?start-base:0;
    __builtin_memcpy(p->guid,guid,16);
    p->after=p->before;
    if(p->blank)dp_init(p,id);
    if(p->shrink){
        p->original=f;
        dp_reduce(p);
        dp_put64(p->after.entries+(p->shrink-1)*128+40,start-1);
    }
    uint8_t *e=p->after.entries+(p->part-1)*128;
    __builtin_memcpy(e,dp_esp,16);__builtin_memcpy(e+16,guid,16);
    dp_put64(e+32,p->first);dp_put64(e+40,p->first+p->count-1);
    for(unsigned i=0;i<8;i++)e[56+i*2]=(uint8_t)"NativeOS"[i];
    uint32_t crc=dp_crc(p->after.entries,sizeof p->after.entries);
    for(unsigned i=0;i<2;i++){
        uint8_t *h=p->after.header[i];
        dp_put32(h+88,crc);dp_put32(h+16,dp_header_crc(h));
    }
    if(!dp_check_headers(&p->after,p->blocks))return "Invalid proposed GPT.";
    p->seal=dp_seal(p);p->phase=DP_SELECTED;
    return NULL;
}

typedef struct {uint64_t lba;unsigned n;const uint8_t *before,*after;} DiskEdit;
static unsigned dp_edits(DiskPlan *p,DiskEdit *edits){
    unsigned n=0;
    const DiskFat *o=&p->original,*v=&p->reduced;
    // Shrink filesystem first. The original GPT still covers both shapes
    // until a verified, smaller filesystem is ready.
    if(p->shrink){
        for(unsigned j=0;j<2;j++){
            unsigned i=1-j;
            uint64_t base=p->old_first+6*i;
            edits[n++]=(DiskEdit){base+1,1,o->info[i],v->info[i]};
            edits[n++]=(DiskEdit){base,1,o->boot[i],v->boot[i]};
        }
    }
    // UEFI §5.3.2. Write and verify the backup before touching the primary.
    const DiskMap *a=&p->before,*b=&p->after;
    for(unsigned j=0;j<2;j++){
        unsigned i=1-j;
        edits[n++]=(DiskEdit){i?p->blocks-33:2,DP_TABLE,a->entries,b->entries};
        edits[n++]=(DiskEdit){i?p->blocks-1:1,1,a->header[i],b->header[i]};
    }
    if(p->blank)edits[n++]=(DiskEdit){0,1,a->mbr,b->mbr};
    return n;
}
static int dp_write(DiskPlan *p,const DiskIO *io,const DiskEdit *x,const uint8_t *data){
    return io->write(io->ctx,x->lba,x->n,data)&&io->flush(io->ctx)&&
           dp_same(p,io,x->lba,x->n,data);
}
static int dp_revert(DiskPlan *p,const DiskIO *io,const DiskEdit *x){
    if(!dp_read(io,x->lba,x->n,p->scratch))return 0;
    if(same_bytes(p->scratch,x->before,x->n*512))return 1;
    // A partial multi-sector write is recoverable. A torn sector or a
    // change by another writer needs inspection, never overwrite it here.
    for(unsigned i=0;i<x->n*512;i+=512)
        if(!same_bytes(p->scratch+i,x->before+i,512)&&
           !same_bytes(p->scratch+i,x->after+i,512))return 0;
    return dp_write(p,io,x,x->before);
}
static int dp_undo(DiskPlan *p,const DiskIO *io,const DiskEdit *edits,unsigned n,int saved){
    if(saved){
        // A complete map exists. Restore the backup GPT before the primary,
        // then enlarge the FAT volume inside its original partition bounds.
        unsigned map=n-4-p->blank;
        for(unsigned i=map;i<n;i++)if(!dp_revert(p,io,edits+i))return 0;
        for(unsigned i=0;i<map;i++)if(!dp_revert(p,io,edits+i))return 0;
    }else{
        // Undo an interrupted save from the damaged copy backwards. Keep
        // the intact copy available until the other one is back in place.
        while(n)if(!dp_revert(p,io,edits+--n))return 0;
    }
    return io->flush(io->ctx)&&dp_verify(p,io,0);
}
static const char *dp_commit(DiskPlan *p,const DiskIO *io,int restore){
    if(!p||!io||!io->read||!io->write||!io->flush||io->blocks!=p->blocks||
       p->phase!=(restore?DP_SAVED:DP_SELECTED)||p->seal!=dp_seal(p))
        return restore?"Cannot restore this disk plan. Inspect disk before retrying.":
                       "No matching disk plan. Refresh before saving.";
    p->phase=DP_STOPPED;
    if(!io->flush(io->ctx)||!dp_verify(p,io,restore)||(!restore&&p->blank&&!dp_blank(p,io)))
        return restore?"Disk changed. Metadata not restored. Inspect disk before retrying.":
                       "Disk changed or unavailable. No writes attempted.";
    DiskEdit edits[9];
    unsigned n=dp_edits(p,edits),touched=0;
    if(!restore){
        while(touched<n){
            const DiskEdit *x=edits+touched;
            if(!dp_same(p,io,x->lba,x->n,x->before))break;
            touched++;
            if(!dp_write(p,io,x,x->after))goto failed;
        }
        if(touched==n&&dp_verify(p,io,1)){
            p->phase=DP_SAVED;
            return NULL;
        }
    }
failed:
    if(dp_undo(p,io,edits,restore?n:touched,restore))
        return restore?NULL:"Save failed. Original partition metadata restored.";
    return "Disk state uncertain. Stop and inspect the disk before retrying.";
}
static const char *disk_apply(DiskPlan *p,const DiskIO *io){return dp_commit(p,io,0);}
static inline const char *disk_restore(DiskPlan *p,const DiskIO *io){return dp_commit(p,io,1);}
