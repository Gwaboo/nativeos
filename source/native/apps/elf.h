// Trusted local applications only. Accept exactly the two independently
// compiled Elapsed objects. No general linking, imports or relocations.
#ifndef NATIVE_ELAPSED_ELF_H
#define NATIVE_ELAPSED_ELF_H
#include "../design/native.h"
#include "pins.h"
enum { APP_PAGE=4096, APP_STATE=16 };
typedef struct {
    uint8_t id[16];
    uint16_t type,machine;
    uint32_t version;
    uint64_t entry,program,sections;
    uint32_t flags;
    uint16_t bytes,program_size,program_count,section_size,count,names;
} AppElf;
typedef struct {
    uint32_t name,type;
    uint64_t flags,address,offset,size;
    uint32_t link,info;
    uint64_t align,stride;
} AppSection;
typedef struct {
    uint32_t name;
    uint8_t type,other;
    uint16_t section;
    uint64_t offset,size;
} AppSymbol;
_Static_assert(sizeof(AppElf)==64&&sizeof(AppSection)==64&&sizeof(AppSymbol)==24,"ELF64");
typedef struct {
    _Alignas(16) NativeAppInfo info;
    unsigned text,length;
} AppImage;
static int app_compatible(const NativeAppInfo *m){
    return m->bytes==sizeof *m&&m->major==N_APP_MAJOR&&m->min_minor<=N_APP_MINOR&&
        !(m->required&~(uint64_t)(N_TEXT|N_ALARM))&&!m->reserved&&m->state_bytes<=APP_STATE;
}
static int app_string(const uint8_t *bytes,const AppSection *strings,unsigned at,const char *s){
    while(at<strings->size){
        if(bytes[strings->offset+at++]!=(uint8_t)*s)return 0;
        if(!*s++)return 1;
    }
    return 0;
}
// The GCC fixture is deliberately narrow. Reject extra sections, including
// unwinding, executable stack requests and even unused relocation tables.
static int app_parse(const uint8_t *bytes,unsigned length,AppImage *out){
    static const uint8_t ident[16]={0x7f,'E','L','F',2,1,1};
    static const struct {const char *name;unsigned type,flags;} profile[]={
        {"",0,0},{".text",1,6},{".data",1,3},{".bss",8,3},{".rodata",1,2},
        {".note.GNU-stack",1,0},{".symtab",2,0},{".strtab",3,0},{".shstrtab",3,0}
    };
    AppElf h;AppSection s[sizeof profile/sizeof profile[0]];
    if(!bytes||length<sizeof h+sizeof s||length>APP_PAGE)return 0;
    __builtin_memcpy(&h,bytes,sizeof h);
    for(unsigned i=0;i<sizeof ident;i++)if(h.id[i]!=ident[i])return 0;
    if(h.type!=1||h.machine!=62||h.version!=1||h.entry||h.program||h.flags||
       h.bytes!=sizeof h||h.program_size||h.program_count||h.section_size!=sizeof *s||
       h.count!=sizeof s/sizeof *s||h.names!=8||h.sections!=length-sizeof s||
       (h.sections&7))return 0;
    __builtin_memcpy(s,bytes+h.sections,sizeof s);
    uint64_t end=sizeof h;
    for(unsigned i=0;i<h.count;i++){
        if(s[i].type!=profile[i].type||s[i].flags!=profile[i].flags||s[i].address)return 0;
        if(i!=6&&(s[i].link||s[i].info||s[i].stride))return 0;
        if(!i){
            if(s[i].name||s[i].align||s[i].size||s[i].offset)return 0;
            continue;
        }
        uint64_t a=s[i].align;
        // sh_addralign constrains the loaded address. GNU as may pack a
        // 16-byte-aligned record on an 8-byte boundary in the file.
        uint64_t file_align=a>8?8:a;
        if(!a||a>APP_PAGE||(a&(a-1))||(s[i].offset&(file_align-1))||s[i].offset<end||
           s[i].offset>h.sections||s[i].size>h.sections-s[i].offset)return 0;
        end=s[i].offset+s[i].size;
    }
    for(unsigned i=0;i<h.count;i++)if(!app_string(bytes,s+8,s[i].name,profile[i].name))return 0;
    AppSymbol sym[4];
    if(!s[1].size||s[2].size||s[3].size||s[4].size!=sizeof(NativeAppInfo)||
       s[4].align>_Alignof(AppImage)||s[5].size||
       s[6].size!=sizeof sym||s[6].link!=7||s[6].info!=2||s[6].stride!=sizeof *sym)return 0;
    __builtin_memcpy(sym,bytes+s[6].offset,sizeof sym);
    // Null, local absolute FILE, global FUNC and global OBJECT, in that order.
    static const unsigned types[]={0,4,0x12,0x11},sections[]={0,0xfff1,1,4};
    static const char *const names[]={"","elapsed.c","native_app_step","native_app_info"};
    for(unsigned i=0;i<4;i++){
        if(sym[i].type!=types[i]||sym[i].other||sym[i].section!=sections[i]||sym[i].offset||
           sym[i].size!=(i<2?0:s[sections[i]].size)||!app_string(bytes,s+7,sym[i].name,names[i]))return 0;
    }
    _Alignas(16) NativeAppInfo info;
    __builtin_memcpy(&info,bytes+s[4].offset,sizeof info);
    if(!app_compatible(&info))return 0;
    *out=(AppImage){info,(unsigned)s[1].offset,(unsigned)s[1].size};
    return 1;
}
// Copy only after the complete, host-owned file matches a pinned version.
// No storage address or mutable package record survives this operation.
static int app_load(const uint8_t *bytes,unsigned n,unsigned version,uint8_t *page,AppImage *image){
    if(n>APP_PAGE||!page||((uintptr_t)page&(APP_PAGE-1))||!elapsed_matches(version,bytes,n))return 0;
    if(!app_parse(bytes,n,image))return 0;
    __builtin_memcpy(page,bytes+image->text,image->length);
    // Serialise instruction fetch when reusing a previously executed slot.
    unsigned leaf=0;
    __asm__ volatile("cpuid":"+a"(leaf)::"rbx","rcx","rdx","memory");
    return 1;
}
#endif
