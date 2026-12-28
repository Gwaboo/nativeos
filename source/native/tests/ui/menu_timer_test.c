#include <stdio.h>
#include <assert.h>
#include <stdlib.h>
#include "../../../menu/menu.c"
static UINT32 pixels[W*H] __attribute__((aligned(64)));
int main(void){
    screen=(Display){pixels,W,H,W,0};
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
    // Prepared animation spans use the same bounded writer as live UI.
    // Exercise the final tile on a padded framebuffer with reversed colors.
    unsigned stride=W+7;
    UINT32 *mem=calloc((H+2)*stride,sizeof(*mem));assert(mem);
    screen=(Display){mem,W+3,H+2,stride,1};
    origin_x=3;origin_y=1;
    Tile tile={.slot=TILES-1};
    for(int i=0;i<16;i++){
        tile.px[i]=i;
        palette[i]=display_color(0x123400+i);
    }
    views[MANUAL]=(View){&tile,1};
    present(MANUAL);
    for(unsigned y=0;y<H+2;y++)for(unsigned x=0;x<stride;x++){
        unsigned want=0;
        if(y==H&&x>=W+3-16&&x<W+3)want=0x3412|((x-(W+3-16))<<16);
        assert(mem[y*stride+x]==want);
    }
    free(mem);
    puts("PASS two-second countdown, motion sequencing, padded pitch and RGB tile output");
    return 0;
}
