// FatFs keeps its long-name scratch on the caller stack. Never share a
// volume window between active calls, even when waiting for a DMA event.
#include "../core/mutex.h"
static IoMutex volume_gate[FF_VOLUMES],nt_context;
static unsigned mount_generation[FF_VOLUMES];
typedef struct {uint64_t total,free;} SpaceSnapshot;
static SpaceSnapshot snapshot[FF_VOLUMES];

// Standalone host fixtures execute filesystem calls on one stack.
#if __STDC_HOSTED__ && !defined(NATIVE_TASK_TEST)
static void host_lock(IoMutex *m){if(m){m->holder=m;m->depth++;}}
static void host_unlock(IoMutex *m){if(!--m->depth)m->holder=NULL;}
#define FS_LOCK host_lock
#define FS_UNLOCK host_unlock
#else
#define FS_LOCK io_lock
#define FS_UNLOCK io_unlock
#endif
static IoMutex *hold_mutex(IoMutex *m){if(m)FS_LOCK(m);return m;}
static void drop_mutex(IoMutex **m){if(*m)FS_UNLOCK(*m);}
#define HOLD_MUTEX(name,gate) IoMutex *name __attribute__((cleanup(drop_mutex)))=hold_mutex(gate)
#define VOLUME_HOLD(id) \
    unsigned locked_volume=(id); \
    HOLD_MUTEX(window,volume_gate+locked_volume); \
    HOLD_MUTEX(nt_heap_gate,is_nt(locked_volume)?&nt_context:NULL)
// A mount may have been replaced between queueing and handoff. In that
// case reject the original path even if the new drive uses the same name.
#define VOLUME_LIVE(id,fail) \
    unsigned expected_mount=mount_generation[(id)]; \
    VOLUME_HOLD(id); \
    if(expected_mount!=mount_generation[locked_volume])return (fail)

static void space_refresh(unsigned p){
    SpaceSnapshot *s=snapshot+p;
    if(is_nt(p)){nt_space(p-2,&s->total,&s->free);return;}
    FATFS *f=p>=2?usb_fs+(p-2):p?&efi_fs:&fs;
    if(f->n_fatent<2||f->free_clst>f->n_fatent-2)return;
    s->total=(uint64_t)(f->n_fatent-2)*f->csize*512;
    s->free=(uint64_t)f->free_clst*f->csize*512;
}
static void space_prime(unsigned p){
    if(!is_nt(p)){
        char drive[]={'0'+p,':',0};
        FATFS *f=NULL;
        DWORD count;
        if(f_getfree(drive,&count,&f)!=FR_OK)return;
    }
    space_refresh(p);
}
