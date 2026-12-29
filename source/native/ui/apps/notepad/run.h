// Run only the text visible in Notepad. No disk access, native code,
// file updates or execution of a downloaded binary is involved.
#include "dev/cc.h"
static NativeCResult note_result;
static int note_compiler;
#ifdef NATIVE_TINYCC
#include "dev/tiny/rv.h"
static void note_tiny_run(void){
    if(pad.prompt||desk.borrowed)return;
    note_compiler=1;
#if __STDC_HOSTED__
    static unsigned char guest[RV_RAM];
    tiny_run(pad.text,str_count(pad.text),&note_result,guest,NULL);
#else
    uint64_t base=pages_get(RV_RAM/4096,0);
    tiny_run(pad.text,str_count(pad.text),&note_result,(unsigned char *)(uintptr_t)base,device_turn);
    if(base)pages_put(base);
#endif
    if(!note_result.error)pad.source=1;
    pad.prompt=NOTE_C_RESULT;
}
#endif
static void note_run(void){
    if(pad.prompt||desk.borrowed)return;
    note_compiler=0;
    // The desktop task keeps the document pinned during dispatch. No
    // borrowed input is allowed to edit it during a compiler checkpoint.
#if !__STDC_HOSTED__
    native_c_steps(pad.text,str_count(pad.text),&note_result,device_turn);
#else
    native_c_run(pad.text,str_count(pad.text),&note_result);
#endif
    if(!note_result.error)pad.source=1;
    pad.prompt=NOTE_C_RESULT;
}
static inline void note_sample(const unsigned char *source,unsigned length){
    nav_open(APP_NOTEPAD);
    if(pad.dirty||pad.prompt){
        note_status("Save or discard this document before opening the sample.");return;
    }
    if(!native_c_validate((const char *)source,length)){
        note_status("The C sample is unavailable.");return;
    }
    note_reset();
    unsigned size=0;
    for(unsigned i=0;i<length;i++){
        if(source[i]=='\r'&&i+1<length&&source[i+1]=='\n')continue;
        pad.text[size++]=source[i]=='\r'?'\n':(char)source[i];
    }
    pad.text[size]=0;pad.source=1;pad.dirty=1;
    note_status("Sample copy   /   F5 runs the C subset");
}
static void note_result_dialog(Bounds d){
    int x=d.x+18,right=d.x+d.w-18;
    if(pad.prompt==NOTE_C_GUIDE){
        label(x,d.y+31,right,19,FG,"Run C subset   /   F5");
        label(x,d.y+58,right,16,DESK_DIM,"int main(void) { int x = 6; return x * 7; }");
        label(x,d.y+84,right,16,DESK_DIM,"Integers, puts, if, for, while. Use braces and initialize locals.");
        label(x,d.y+126,d.x+392,16,DESK_DIM,"2 KiB of source   /   4096 steps");
    }else{
        char line[96];
        label(x,d.y+31,right,19,FG,note_compiler?
              (note_result.error?"TinyCC   /   Stopped":"TinyCC   /   Finished"):
              (note_result.error?"C subset   /   Stopped":"C subset   /   Finished"));
        if(note_result.error){
            if(note_compiler)append_text(line,"RV64 guest");
            else number(append_text(line,"Line "),note_result.line);
            label(x,d.y+60,right,17,WARM,line);
            label(x,d.y+88,right,17,FG,note_result.error);
        }else{
            char *s=append_text(line,"Returned ");
            unsigned v=(unsigned)note_result.value;
            if(note_result.value<0){*s++='-';v=0u-v;}
            number(s,v);
            label(x,d.y+60,right,17,GREEN,line);
            label(x,d.y+88,right,17,FG,note_result.output);
        }
        append_text(number(line,note_result.steps),note_compiler?" guest instructions":" steps");
        label(x,d.y+126,d.x+392,16,DESK_DIM,line);
    }
    paint_button(d,dialog_buttons[DIALOG_APPLY],"OK",1);
}
