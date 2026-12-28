#include <stdio.h>
#include <assert.h>
#include "../../menu/menu.c"
static UINT32 pixels[W*H] __attribute__((aligned(64)));
int main(void){
    for(unsigned t=0;t<TILES;t++)dest[t]=pixels+16*t;
    palette[0]=0x04080e;
    unsigned source=0;
    assert(AUTO_FRAMES==240&&SELECT==120&&MANUAL+12==VIEWS);
    for(unsigned frame=0;frame<AUTO_FRAMES;frame++){
        unsigned n=source_end(frame);
        assert(n>source&&n<=source+2&&n<=MANUAL);
        source=n;
        draw_countdown(frame);
        if(frame>=INTRO&&frame<INTRO+SELECT){
            const Font *digit=frame<INTRO+60?&Sec2:&Sec1;
            for(int y=0;y<12;y++)for(int x=0;x<26;x++)
                assert(pixels[(496+y)*W+417+x]==tint(palette[0],0x65fce7,digit->p[y*26+x]));
        }
    }
    assert(source==MANUAL);
    puts("PASS two-second selection, 60 frames per numeral, all motion deltas and fade");
    return 0;
}
