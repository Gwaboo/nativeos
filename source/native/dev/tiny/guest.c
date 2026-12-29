#include "runtime.h"
#include "tcc.h"
#undef CONFIG_TCC_SEMLOCK
#include "libtcc.c"
int guest(const char *source){
    TCCState *s=tcc_new();
    tcc_set_error_func(s,NULL,error);
    s->nostdlib=s->nostdinc=1;
    tcc_set_output_type(s,TCC_OUTPUT_MEMORY);
    tcc_add_include_path(s,".");
    tcc_add_symbol(s,"puts",print_line);
    if(tcc_compile_string(s,source)||tcc_relocate(s,TCC_RELOCATE_AUTO))abort();
    int (*entry)(void)=tcc_get_symbol(s,"main");
    if(!entry)error(NULL,"Missing main");
    message(2,NULL);
    return entry();
}
