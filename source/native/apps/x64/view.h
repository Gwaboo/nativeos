#ifndef NX64_VIEW_H
#define NX64_VIEW_H
#include <stddef.h>
#include "../napp.h"
// Local C programs opt into a window by returning a valid NW1 reply.
// The mailbox occupies the top of the app's data area below its puts buffer.
#include "image.h"
enum { NX_MAIL_OFFSET=0xfe00,NX_MAIL_WINDOW=0x31574e };
#include "../../dev/tiny/include/native.h"
typedef NativeWindow NxLocalMail;
_Static_assert(offsetof(NxLocalMail,title)==56&&offsetof(NxLocalMail,line)==89&&
               NX_MAIL_OFFSET+sizeof(NxLocalMail)<=NX64_CAP-NX64_HEADER-48,"NW1 mailbox");
_Static_assert(NA_OPEN==0&&NA_TIMER==1&&NA_RIGHT==7&&NAPP_ROWS==4&&NAPP_TEXT==64,
               "NW1 events and dimensions");
static int nx_printable(const char *p,unsigned cap){
    for(unsigned i=0;i<cap;i++){
        if(!p[i])return 1;
        if(p[i]<32||p[i]>126)return 0;
    }
    return 0;
}
static int nx_valid_view(const NxLocalMail *m){
    if(m->magic!=NX_MAIL_WINDOW||!m->title[0]||!nx_printable(m->title,sizeof m->title))return 0;
    if(m->after_ms&&(m->after_ms<NAPP_MIN_MS||m->after_ms>NAPP_MAX_MS))return 0;
    for(unsigned i=0;i<NAPP_ROWS;i++)if(!nx_printable(m->line[i],sizeof m->line[i]))return 0;
    return 1;
}
#endif
