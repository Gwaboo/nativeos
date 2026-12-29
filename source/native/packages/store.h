// On-device catalogue, app selection and recovery. Core 0 owns the snapshot.
// Package names, permissions and file paths are host policy, never file input.
#ifndef NATIVE_STORE_H
#define NATIVE_STORE_H
#include <stddef.h>
#include <stdint.h>
#include "drivers/audio/profile.h"
#ifdef NATIVE_STORE_TEST
#include "test_root.h"
#else
#include "release.h"
#endif

extern int ws_idle(void),ws_stat(const char *,unsigned,unsigned *),ws_close(unsigned);
extern int ws_open(const char *,unsigned,unsigned *),ws_change(unsigned,const char *,const char *);
extern int ws_io(unsigned,int,uint64_t,uint8_t *,unsigned,unsigned *);
extern void ws_save_begin(void),ws_save_end(void);
extern int volume_space(unsigned,uint64_t *,uint64_t *);
extern int native_manifest_valid(const uint8_t *,const uint8_t *);
extern int firmware_sha256(const uint8_t *,uintptr_t,const uint8_t *);

#define STORE_DIR "/workspace/.native-apps"
enum { STORE_AUDIO=2, STORE_COUNT=3, STORE_OBJECT=4096, STORE_SOURCE=2048, STORE_LIMIT=6512 };
typedef struct {
    uint8_t id[16];
    uint32_t version,kind,arch,abi_min,abi_max,services,dependencies,bytes;
    uint8_t digest[32];
} StoreEntry;
typedef struct {
    uint8_t magic[8];
    uint32_t generation,count;
    uint64_t issued,expires;
    StoreEntry app[STORE_COUNT];
    uint8_t signature[64];
} StoreManifest;
typedef struct { StoreManifest m; uint8_t bytes[STORE_OBJECT+STORE_SOURCE+HA_PROFILE_BYTES]; } StoreBundle;
typedef struct {
    StoreManifest m;
    uint64_t sequence;
    uint32_t index,removed,crc,reserved;
} StoreReceipt;
_Static_assert(sizeof(StoreEntry)==80&&offsetof(StoreManifest,signature)==272&&
               sizeof(StoreManifest)==336&&sizeof(StoreBundle)==STORE_LIMIT,"catalogue layout");
_Static_assert(sizeof(StoreReceipt)==360,"receipt layout");

static const char *store_status="No catalogue. Import native.cat from USB or Workspace.";
static const char *const store_caches[]={STORE_DIR "/catalog2.0",STORE_DIR "/catalog2.1"};
static const char *const store_dirs[]={STORE_DIR "/elapsed",STORE_DIR "/counter",STORE_DIR "/alc255"};
static const char *const store_names[]={"/elapsed.o","/counter.c","/preview.dat"};
typedef struct {
    StoreReceipt receipt;
    // A newer signed receipt can survive while its payload is lost. Keep
    // its generation floor and permit replacing only this exact receipt.
    StoreReceipt damaged;
    unsigned slot;
    uint8_t data[STORE_OBJECT+1];
} StoreSelection;
static StoreSelection store_active[STORE_COUNT];
static StoreBundle store_catalog;
static int store_cache_slot=-1;
static unsigned store_busy;

static int store_message(const char *message,int ok){store_status=message;return ok;}
static unsigned store_installed(unsigned index){
    if(index>=STORE_COUNT)return 0;
    const StoreReceipt *r=&store_active[index].receipt;
    return !r->sequence||r->removed?0:r->m.app[index].version;
}
static unsigned store_available(unsigned index){
    return index<STORE_COUNT?store_catalog.m.app[index].version:0;
}
static const uint8_t *store_payload(unsigned index,unsigned *length){
    *length=0;
    if(!store_installed(index))return NULL;
    *length=store_active[index].receipt.m.app[index].bytes;
    return store_active[index].data;
}
static void store_audio_sync(void){
    unsigned length;
    const uint8_t *p=store_payload(STORE_AUDIO,&length);
    ha_profile_set(p,length);
}
static int store_signed(const StoreManifest *m){
    static const uint8_t ids[STORE_COUNT][16]={"elapsed","counter","alc255"};
    static const unsigned limit[STORE_COUNT]={STORE_OBJECT,STORE_SOURCE,HA_PROFILE_BYTES};
    if(!eq(m->magic,(const uint8_t *)"NCATv2\r\n",8)||m->generation<3||m->count!=STORE_COUNT||
       !m->issued||m->issued>=m->expires)return 0;
    for(unsigned i=0;i<STORE_COUNT;i++){
        const StoreEntry *a=m->app+i;
        if(!eq(a->id,ids[i],16)||!a->version||a->kind!=i+1||a->arch!=(i?0u:1u)||
           a->abi_min!=1||a->abi_max!=1||a->services!=(i?0u:3u)||a->dependencies||
           !a->bytes||a->bytes>limit[i])return 0;
    }
    return native_manifest_valid(store_root,(const uint8_t *)m);
}
static int store_fresh(const StoreManifest *m){
    uint64_t now=wall_seconds(ticks());
    return now&&now>=m->issued&&now<m->expires;
}
static int store_validate(unsigned i,const StoreEntry *a,const uint8_t *data){
    if(!firmware_sha256(data,a->bytes,a->digest))return 0;
    if(i==STORE_AUDIO)return ha_profile_valid(data,a->bytes);
    if(i)return native_c_validate((const char *)data,a->bytes);
    return elapsed_matches(a->version,data,a->bytes);
}
static const uint8_t *store_blob(const StoreBundle *b,unsigned i){
    const uint8_t *p=b->bytes;
    for(unsigned j=0;j<i;j++)p+=b->m.app[j].bytes;
    return p;
}
static int store_bundle_ok(const StoreBundle *b,unsigned size){
    if(size<sizeof b->m||!store_signed(&b->m))return 0;
    unsigned need=sizeof b->m;
    for(unsigned i=0;i<STORE_COUNT;i++)need+=b->m.app[i].bytes;
    if(need!=size)return 0;
    for(unsigned i=0;i<STORE_COUNT;i++)
        if(!store_validate(i,b->m.app+i,store_blob(b,i)))return 0;
    return 1;
}
static int store_forward(const StoreManifest *from,const StoreManifest *to){
    if(!from->generation)return 1;
    if(to->generation<from->generation)return 0;
    if(to->generation==from->generation)return eq(from->signature,to->signature,64);
    for(unsigned i=0;i<STORE_COUNT;i++){
        const StoreEntry *a=from->app+i,*b=to->app+i;
        if(a->version>b->version||(a->version==b->version&&!eq(a->digest,b->digest,32)))return 0;
    }
    return 1;
}
static int store_accepts(const StoreManifest *to){
    if(!store_forward(&store_catalog.m,to))return 0;
    for(unsigned i=0;i<STORE_COUNT;i++)
        if(!store_forward(&store_active[i].receipt.m,to)||
           !store_forward(&store_active[i].damaged.m,to))return 0;
    return 1;
}
// 0 means absent, negative means a read or shape error. Check the open
// file's length, so a rename between path lookup and open cannot hide a tail.
static int store_read(const char *path,void *data,unsigned cap){
    unsigned h,n=0,a[3];
    int rc=ws_open(path,1,&h);
    if(rc)return rc==2?0:-1;
    int ok=!ws_stat(NULL,h,a)&&!a[2]&&a[0]&&a[0]<=cap&&
           !ws_io(h,0,0,data,a[0],&n)&&n==a[0];
    return ws_close(h)||!ok?-1:(int)n;
}
static int store_folder(const char *path){
    unsigned a[3];
    int rc=ws_stat(path,0,a);
    return rc==2?!ws_change(14,path,NULL):!rc&&(a[1]&0170000)==0040000;
}
// Publish a new sibling only after close and byte-for-byte read-back. A
// previous power cut may have stranded a staging file. Skip existing names
// without truncating them. Only inactive receipt/cache slots are replaced.
static int store_write(const char *path,const void *src,unsigned size,int replace){
    char tmp[112];
    uint8_t check[STORE_LIMIT];
    unsigned h,n=0,a[3];
    if(!size||size>sizeof check)return 0;
    for(unsigned k=0;;k++){
        if(k==8)return 0;
        number(append_text(append_text(tmp,path),".stage."),k);
        if(ws_stat(tmp,0,a)==2)break;
    }
    if(ws_open(tmp,2|8|32,&h))return 0;
    int rc=ws_io(h,1,0,(uint8_t *)src,size,&n);
    int ok=!ws_close(h)&&!rc&&n==size&&store_read(tmp,check,sizeof check)==(int)size&&
           eq(src,check,size)&&(!replace||!ws_change(13,path,NULL))&&!ws_change(18,tmp,path);
    if(!ok)ws_change(13,tmp,NULL);
    return ok;
}
static void store_path(char *path,unsigned i,unsigned v,int file){
    char *p=number(append_text(append_text(path,store_dirs[i]),"/v"),v);
    if(file)append_text(p,store_names[i]);
}
static void store_record_path(char *path,unsigned i,unsigned slot){
    number(append_text(append_text(path,store_dirs[i]),"/state."),slot);
}
static uint32_t store_crc(const StoreReceipt *r){
    return ~crc_feed(~0u,(const uint8_t *)r,offsetof(StoreReceipt,crc));
}
// 21.0 left exactly one released catalogue. Pin its complete manifest
// including the signature, exclusively for existing receipts. It grants
// no authority to import legacy catalogues or install a driver profile.
static int store_legacy(const StoreManifest *m){
    static const uint8_t digest[32]={
        0x0c,0x26,0x29,0x6c,0x97,0x75,0x1d,0x22,0x0a,0x3e,0x58,0xd1,0x5f,0xb4,0x4c,0x82,
        0x11,0x4e,0x60,0x8b,0x18,0x00,0x33,0x33,0x80,0xc6,0xc3,0x59,0x86,0x6d,0xdb,0xc3
    };
    static const uint8_t blank[sizeof(StoreEntry)];
    if(m->count!=2||!eq((const uint8_t *)&m->app[2],blank,sizeof blank))return 0;
    uint8_t old[256];
    cp(old,(const uint8_t *)m,192);
    cp(old+192,m->signature,64);
    return firmware_sha256(old,sizeof old,digest);
}
// Each receipt includes the signed manifest, so removing the USB drive or
// expiring a catalogue cannot prevent a verified installed app from opening.
static int store_record(const char *path,unsigned i,StoreReceipt *r){
    int n=store_read(path,r,sizeof *r);
    if(n<=0)return n;
    if(n==280&&i<STORE_AUDIO){
        uint8_t old[280];
        cp(old,(const uint8_t *)r,sizeof old);
        if(~crc_feed(~0u,old,272)!=u32le(old+272))return -1;
        zero((uint8_t *)r,sizeof *r);
        cp((uint8_t *)r,old,192);
        cp(r->m.signature,old+192,64);
        cp((uint8_t *)&r->sequence,old+256,24);
        r->crc=store_crc(r);
        n=sizeof *r;
    }
    if(n!=sizeof *r||r->index!=i||!r->sequence||r->removed>1||r->reserved||
       !(store_signed(&r->m)||(i<STORE_AUDIO&&store_legacy(&r->m))))return -1;
    return r->crc==store_crc(r)?1:-2;
}
static void store_restore(unsigned i){
    StoreSelection *s=store_active+i;
    StoreReceipt r[2];
    char path[96];
    int ok[2];
    for(unsigned k=0;k<2;k++){
        store_record_path(path,i,k);
        ok[k]=store_record(path,i,r+k)==1;
    }
    if(ok[0]&&ok[1]&&r[0].sequence==r[1].sequence)return;
    unsigned k=ok[1]&&(!ok[0]||r[1].sequence>r[0].sequence);
    for(unsigned attempt=0;attempt<2;attempt++,k^=1){
        if(!ok[k])continue;
        const StoreEntry *a=r[k].m.app+i;
        if(!r[k].removed){
            store_path(path,i,a->version,1);
            if(store_read(path,s->data,STORE_OBJECT)!=(int)a->bytes||!store_validate(i,a,s->data)){
                if(!attempt){s->damaged=r[k];s->slot=k;}
                continue;
            }
            s->data[a->bytes]=0;
        }
        s->receipt=r[k];s->slot=k;
        return;
    }
}
static int store_load_catalog(const char *path,int slot){
    StoreBundle candidate={0};
    int n=store_read(path,&candidate,sizeof candidate);
    if(n<=0||!store_bundle_ok(&candidate,n)||!store_accepts(&candidate.m))return 0;
    store_catalog=candidate;
    store_cache_slot=slot;
    return 1;
}
static void store_init(void){
    zero((uint8_t *)store_active,sizeof store_active);
    zero((uint8_t *)&store_catalog,sizeof store_catalog);
    ha_profile_set(NULL,0);
    store_cache_slot=-1;
    if(!ws_idle()){store_status="Workspace busy.";return;}
    for(unsigned i=0;i<STORE_COUNT;i++)store_restore(i);
    store_audio_sync();
    store_load_catalog("/workspace/native.cat",-1);
    for(int i=0;i<2;i++)store_load_catalog(store_caches[i],i);
    if(!store_catalog.m.generation)store_status="No valid catalogue. Import native.cat.";
    else store_status=store_fresh(&store_catalog.m)?"Verified offline catalogue.":"Check clock or import a current catalogue.";
}
// File and HTTPS callers enter the same validation and commit path. Copy
// borrowed data before hashing, which may yield to unrelated device work.
static inline int store_download(const uint8_t *bytes,unsigned size){
    if(!bytes||size<=sizeof(StoreManifest)||size>STORE_LIMIT)
        return store_message("Incomplete or oversized catalogue.",0);
    if(store_busy||!ws_idle())return store_message("Workspace busy. Try again.",0);
    StoreBundle candidate={0},check;
    cp((uint8_t *)&candidate,bytes,size);
    store_busy=1;
    int valid=store_bundle_ok(&candidate,size);
    store_busy=0;
    if(!valid)return store_message("Invalid catalogue, signature or application.",0);
    if(!store_fresh(&candidate.m))return store_message("Catalogue expired or clock unavailable.",0);
    if(!store_accepts(&candidate.m))return store_message("Older or conflicting release rejected.",0);
    if(store_cache_slot>=0&&candidate.m.generation==store_catalog.m.generation)
        return store_message("Catalogue already current.",1);
    if(!ws_idle())return store_message("Workspace busy. Try again.",0);
    store_busy=1;
    ws_save_begin();
    int k=store_cache_slot==0?1:0;
    const char *path=store_caches[k];
    int old=store_folder(STORE_DIR)?store_read(path,&check,sizeof check):-1;
    int ok=old>=0&&(!old||(store_bundle_ok(&check,old)&&store_forward(&check.m,&candidate.m)))&&
           store_write(path,&candidate,size,old!=0)&&store_read(path,&check,sizeof check)==(int)size&&
           eq((const uint8_t *)&check,(const uint8_t *)&candidate,size);
    if(ok){store_catalog=candidate;store_cache_slot=k;}
    ws_save_end();
    store_busy=0;
    return ok?store_message("Imported and verified native.cat.",1):
              store_message("Cannot save catalogue. Previous version retained.",0);
}
static int store_import(void){
    uint8_t data[STORE_LIMIT];
    unsigned a[3];
    store_busy=1;
    // USB media may be read only. Never hold the workspace lock while
    // waiting for a removable drive, nor silently ignore an invalid file.
    const char *path=ws_stat("/usb/native.cat",0,a)?"/workspace/native.cat":"/usb/native.cat";
    int n=store_read(path,data,sizeof data);
    store_busy=0;
    if(n<=0)return store_message("Cannot read native.cat on USB or Workspace.",0);
    return store_download(data,n);
}
static int store_commit(unsigned i,int remove){
    StoreSelection *s=store_active+i;
    StoreReceipt next={.m=remove?s->receipt.m:store_catalog.m,.sequence=s->receipt.sequence+1,
                       .index=i,.removed=remove};
    if(!next.sequence)return store_message("Generation limit reached.",0);
    if(remove&&!store_installed(i))return store_message("App is not installed.",0);
    if(!remove){
        if(!store_available(i))return store_message("Import a signed catalogue first.",0);
        if(!store_fresh(&next.m))return store_message("Check clock or import a current catalogue.",0);
        if(!store_accepts(&next.m))return store_message("Older or conflicting release rejected.",0);
        if(store_installed(i)==next.m.app[i].version)return store_message("Already installed.",1);
    }
    const StoreEntry *a=remove?s->receipt.m.app+i:next.m.app+i;
    char path[96],record[96];
    uint8_t check[STORE_OBJECT+1];
    if(!store_folder(STORE_DIR)||!store_folder(store_dirs[i]))return store_message("Cannot create app folder.",0);
    unsigned slot=s->receipt.sequence?(s->slot^1):s->slot;
    StoreReceipt prior;
    if(s->receipt.sequence){
        store_record_path(record,i,s->slot);
        if(store_record(record,i,&prior)!=1||
           !eq((const uint8_t *)&prior,(const uint8_t *)&s->receipt,sizeof prior))
            return store_message("Installation changed. Restart and retry.",0);
    }
    store_record_path(record,i,slot);
    int old=store_record(record,i,&prior);
    if(old==-1||(old==-2&&!s->receipt.sequence))
        return store_message("Receipt conflict. Check Workspace.",0);
    if(old==1&&prior.sequence>=next.sequence){
        if(!eq((const uint8_t *)&prior,(const uint8_t *)&s->damaged,sizeof prior)||
           prior.sequence==UINT64_MAX)return store_message("Receipt conflict. Check Workspace.",0);
        next.sequence=prior.sequence+1;
        if(remove)next.m=prior.m;
    }
    if(!remove){
        store_path(path,i,a->version,0);
        if(!store_folder(path))return store_message("Cannot create version folder.",0);
        store_path(path,i,a->version,1);
        int bytes=store_read(path,check,STORE_OBJECT);
        const uint8_t *payload=store_blob(&store_catalog,i);
        if(!bytes&&store_write(path,payload,a->bytes,0))bytes=store_read(path,check,STORE_OBJECT);
        if(bytes!=(int)a->bytes||!eq(check,payload,a->bytes)||!store_validate(i,a,check))
            return store_message("App write or verification failed.",0);
    }
    next.crc=store_crc(&next);
    if(!store_write(record,&next,sizeof next,old!=0)||store_record(record,i,&prior)!=1||
       !eq((const uint8_t *)&prior,(const uint8_t *)&next,sizeof next))
        return store_message("Receipt not confirmed. Restart to recover.",0);
    StoreEntry removed=*a;
    s->receipt=next;s->slot=slot;
    zero((uint8_t *)&s->damaged,sizeof s->damaged);
    if(remove){
        a=&removed;
        if(i==STORE_AUDIO)store_audio_sync();
        // Only remove the exact installed file, after the tombstone is durable.
        // Documents, edited copies, and other files in the folder are untouched.
        store_path(path,i,a->version,1);
        if(store_read(path,check,STORE_OBJECT)==(int)a->bytes&&eq(check,s->data,a->bytes))
            ws_change(13,path,NULL);
        return store_message("Removed. User files kept.",1);
    }
    cp(s->data,check,a->bytes);s->data[a->bytes]=0;
    if(i==STORE_AUDIO){
        store_audio_sync();
        return store_message("Profile installed. Applies to matching audio previews only.",1);
    }
    return store_message("Installed and verified. Reopen the app.",1);
}
// Only call on a resumable owner. No firmware calls, download, parsing or
// disk operations run inside the renderer. Fail closed on a shared cursor.
static int store_action(unsigned index,unsigned op){
    if(index>=STORE_COUNT||op<1||op>3)return store_message("Invalid store request.",0);
    if(store_busy||!ws_idle())return store_message("Workspace busy. Try again.",0);
    uint64_t total=0,available=0;
    if(op!=2&&volume_space(0,&total,&available)&&available<STORE_LIMIT+sizeof(StoreReceipt))
        return store_message("Not enough free space in Workspace.",0);
    if(op==3)return store_import();
    store_busy=1;
    ws_save_begin();
    int ok=store_commit(index,op==2);
    ws_save_end();
    store_busy=0;
    return ok;
}
int lab_store(unsigned index,unsigned op,unsigned *versions,unsigned char *status,unsigned cap){
    int ok=!op||store_action(index,op);
    if(op)refresh_status=1;
    for(unsigned i=0;i<STORE_COUNT;i++){
        versions[i*2]=store_installed(i);
        versions[i*2+1]=store_available(i);
    }
    if(cap){
        unsigned n=0;
        while(n+1<cap&&store_status[n]){status[n]=store_status[n];n++;}
        status[n]=0;
    }
    return ok;
}
#endif
