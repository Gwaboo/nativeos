#include <emmintrin.h>
// Original procedural boot scene. No OS, GPU runtime, image files or codec.
typedef unsigned char U8;
typedef unsigned int U32;
typedef struct { int w,h; const U8 *p; } Font;
#include "assets.h"
#define W 1280
#define H 720
#define PI 3.14159265f
#define TAU 6.28318531f
#define REVEAL 1.60f
#define TIMEOUT (REVEAL+3.0f)
#define OUTRO .40f
#ifdef PLATFORM_EFI
static U32 (*field)[W],(*frame)[W];
#else
static U32 field[H][W],frame[H][W];
#endif
static float sat(float x) {return x<0?0:x>1?1:x;}
static float ss(float x) {x=sat(x);return x*x*(3-2*x);}
static float sn(float a){return wave[((int)(a*(4096.f/TAU)+32768.5f))&4095];}
static float cs(float a){return sn(a+PI*.5f);}
static int lo(int a,int b){return a<b?a:b;}
static inline U32 rgb(int r,int g,int b){return (lo(r,255)<<16)|(lo(g,255)<<8)|lo(b,255);}
static inline U32 mix(U32 a,U32 b,U32 k){
    U32 v=256-k;
    return ((((a&0xff00ff)*v+(b&0xff00ff)*k)>>8)&0xff00ff)|
           ((((a&0xff00)*v+(b&0xff00)*k)>>8)&0xff00);
}
static inline U32 plus(U32 a,U32 b){
    U32 s=(a&0xfefefe)+(b&0xfefefe),c=s&0x1010100;
    return (s|(c-(c>>8)))&0xffffff;
}
static void star(float x,float y,U32 c){
    if(x<0||x>=W-1||y<0||y>=H-1) return;
    int l=(int)x, t=(int)y;
    U32 u=(x-l)*256,v=(y-t)*256;
    U32 *p=field[t]+l;
    p[0]=plus(p[0],mix(0,c,((256-u)*(256-v))>>8));
    p[1]=plus(p[1],mix(0,c,(u*(256-v))>>8));
    p=field[t+1]+l;
    p[0]=plus(p[0],mix(0,c,((256-u)*v)>>8));
    p[1]=plus(p[1],mix(0,c,(u*v)>>8));
}
static void rect(int x,int y,int w,int h,U32 c,int a){
    for(int i=y;i<y+h;i++)for(int j=x;j<x+w;j++)
        frame[i][j]=mix(frame[i][j],c,a);
}
static void label(int x,int y,Font f,U32 c,int a){
    for(int i=0;i<f.h;i++)for(int j=0;j<f.w;j++){
        int k=(f.p[i*f.w+j]*a)>>8;
        frame[i+y][j+x]=mix(frame[i+y][j+x],c,k);
    }
}
static void slash(int x,int y,int h,int dx,int weight,U32 c,int a){
    for(int i=0;i<h;i++){
        int loc=256*x+256*dx*i/h,j=loc>>8,t=loc&255;
        rect(j,y+i,1,1,c,a*(256-t)/256);
        rect(j+1,y+i,weight-1,1,c,a);
        rect(j+weight,y+i,1,1,c,a*t/256);
    }
}
// Native website mark. All three bars rise 28 units over a 20-unit run.
// Use the same geometry for the corner signature and the particle target.
static float stripe(int bar,float u,float v){
    return 12*bar+9*u+20*(1-v);
}
static void signature(U32 ink,U32 text,int alpha){
    for(int j=0;j<3;j++)slash(96+(int)stripe(j,0,0),63,28,-20,9,ink,alpha);
    // Compact vector capitals on a 14 x 18 grid. Sample only the small header.
    static const int start[]={0,19,39,58,66,86},width[]={14,16,14,3,16,12};
    for(int glyph=0;glyph<6;glyph++)for(int y=0;y<18;y++)for(int x=0;x<width[glyph];x++){
        int coverage=0;
        for(int i=0;i<16;i++){
            float a=x+((i&3)+.5f)*.25f,b=y+((i>>2)+.5f)*.25f;
            float d=a<8?8-a:a-8;
            switch(glyph){
            case 0:coverage+=a<3||a>11||(a>b*.61f-.5f&&a<b*.61f+3.5f);break;
            case 1:coverage+=(d<1.9f+.34f*b&&(d>.34f*b-1.3f||(b>10.8f&&b<13.5f)));break;
            case 2:coverage+=b<2.8f||(a>5.5f&&a<8.5f);break;
            case 3:coverage++;break;
            case 4:coverage+=d<8-.34f*b&&d>4.7f-.34f*b;break;
            case 5:coverage+=a<3||b<2.8f||b>15.2f||(b>7.4f&&b<10.2f&&a<10.5f);break;
            }
        }
        rect(165+start[glyph]+x,68+y,1,1,text,coverage*alpha/16);
    }
}
typedef struct{float x,y,z;} V;
static V vadd(V a,V b){return (V){a.x+b.x,a.y+b.y,a.z+b.z};}
static V vmul(V a,float b){return (V){a.x*b,a.y*b,a.z*b};}
static V cross(V a,V b){return (V){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static V unit(V v){
    float a=v.x*v.x+v.y*v.y+v.z*v.z;
    float b;__asm__("sqrtss %1,%0":"=x"(b):"x"(a));return vmul(v,1.f/b);
}
static V rotate(V v,float z,float x,float y){
    float a=v.x*cs(z)+v.y*sn(z),b=v.y*cs(z)-v.x*sn(z);
    float c=v.z*cs(x)+b*sn(x);
    return (V){a*cs(y)+c*sn(y),b*cs(x)-v.z*sn(x),c*cs(y)-a*sn(y)};
}
static U32 seed;
static float noise(void){seed=1664525*seed+1013904223U;return (seed>>8)/16777216.f;}
static void knot(float t,float reveal,float leave){
    float turn=ss(t/1.5f), start=1-turn;
    float cx=640+267*reveal,cy=360+4*reveal;
    float scale=(66+9*reveal)*(1-.40f*start)*(1-.08f*leave);
    float tint=ss(t/.24f);
    float az=-.18f+t*.115f+.72f*start,ax=.31f*sn(t*.89f)-.06f+.91f*start;
    float ay=.44f*cs(t*.72f)+.19f+.75f*start;
    seed=431;
    // Each ring along the knot carries a twisting bundle of optical filaments.
    for(int i=0;i<1680;i++){
        float q=(i+.24f*sn(4*t))*TAU/1680.f;
        float x=sn(q)+2*sn(2*q),y=cs(q)-2*cs(2*q),z=-1.16f*sn(3*q);
        V center=rotate((V){x,y,z},az,ax,ay);
        V tangent=unit((V){cs(q)+4*cs(2*q),-sn(q)+4*sn(2*q),-3.48f*cs(3*q)});
        V n=unit(cross(tangent,(V){0,0,1}));
        V normal=rotate(n,az,ax,ay),binormal=rotate(cross(tangent,n),az,ax,ay);
        float glow=.5f+.5f*cs(3*q-2.7f*t), flash=glow*glow*glow*glow;
        float join=ss((t-.01f-.37f*(.5f+.5f*cs(3*q)))/.59f);
        float spread=1-join;
        float rim=ss(t*1.9f-.31f);
        // Offset the second circuit by half a step to avoid stacked dots.
        float sweep=((i%840)+(i>=840?.5f:0.f))*TAU/840.f-PI*.5f-.18f;
        float curve=ss((t-1.49f-.145f*sn(3*q))/1.15f);
        float lift=ss((t-1.55f-.10f*cs(q*4))/1.43f);
        float inner=ss((t-1.45f-.09f*cs(q*5))/1.04f);
        float ringLight=.5f+.5f*cs(2*sweep-3.5f*t);
        float shin=ringLight*ringLight*ringLight*ringLight;
        float pulse=.5f+.5f*sn(t*2.f);
        for(int j=0;j<61;j++){
            float frac=j/61.f;
            int finished=(j<33?curve:inner)>=1.f;
            float phase=0,a=0,b=0;
            U32 color=0;
            if(!finished || j==0 || j==27 || j==44)
                phase=TAU*frac+q*2+.6f*t+.54f*sn(q*3-1.5f*t+TAU*frac);
            float jitter=noise();
            if(!finished){
            float r=.56f+.16f*sn(3*q+t+2*frac)+.08f*sn(q*6+12*frac);
            V off=vadd(vmul(normal,cs(phase)),vmul(binormal,sn(phase)));
            V p=vadd(center,vmul(off,r));
            float size=scale*(1+.068f*p.z);
            float u=p.x*size, v=p.y*size;
            float fd=spread*(68+205*jitter);
            a=cx+u*(1-.3f*spread)+fd*sn(q*5+t+phase)+leave*55*cs(phase);
            b=cy+v*(1-.3f*spread)+fd*cs(q*5+t+phase)+leave*55*sn(phase);
            float depth=sat(.58f+p.z*.25f);
            float edge=1-off.z*off.z;
            float value=(.12f+.88f*depth*depth)*(.42f+.84f*edge*edge)*
                (.73f+flash*.88f)*(.62f+.5f*jitter)*(.67f+.33f*join)*tint;
            if(j%7==0)value*=1.65f;
            float blue=sat(.47f-.34f*sn(3*q+1.3f+frac*2)-.27f*p.z);
            float white=value*value;
            color=rgb((int)(value*29+53*white),(int)(value*(192-125*blue)+white*56),
                        (int)(value*(167+75*blue)+white*34));
            }
            // Unwind the outer fibres into a double-turn ring. The rest flow
            // onto paired paths spanning the width of each letter stroke.
            float morph=0;
            if((j<33?curve:inner)>0){
            float tx,ty;
            U32 goal;
            if(j<33){
                float s=(j+.5f)/33.f;
                morph=ss(sat(curve+.11f*sn(TAU*s+3*q)*4*curve*(1-curve)));
                float radius=196+22*s+1.1f*sn(q*6+2*t+TAU*s)*(1-lift);
                float rot=sweep+.36f*sn(q*3+1.7f*t+TAU*s)*(1-curve);
                float a0=rot*4096.f/TAU+4096.f+(j%3)*.47f;
                int n=(int)a0; float m=a0-n;
                tx=radius*((1-m)*wave[(n+1024)&4095]+m*wave[(n+1025)&4095]);
                ty=radius*((1-m)*wave[n&4095]+m*wave[(n+1)&4095]);
                float beam=.5f+.5f*cs(sweep+1.3f*t);
                float strength=(.54f+shin*.42f+.12f*pulse)*(.84f+.28f*sn(s*21-2*t+4*q));
                if(j==0||j==32||j==5)strength+=.58f;
                goal=rgb(strength*(22+61*shin),strength*(93+85*beam),strength*178);
            }else{
                float s=(j-33+.5f)/28.f;
                float ripple=sn(q*3+t+TAU*s)*.115f;
                morph=ss(sat(inner+4*inner*(1-inner)*ripple));
                // Unfold the three website stripes into the three strokes of N.
                // Stagger subpixel samples to keep the diagonal evenly lit.
                int bar=i/560;
                float u=(j-33+((i%5)+.5f)/5.f)/28.f,v=(i%560+.5f)/560.f;
                float unfold=ss((t-3.04f)/.76f);
                float nx=bar==1?-46+92*v:(bar==0?-88:46)+42*u;
                float ny=bar==1?-102+132*v+72*(1-u):-102+204*v;
                tx=(stripe(bar,u,v)-26.5f)*5.4f*(1-unfold)+nx*unfold;
                ty=(v-.5f)*151.2f*(1-unfold)+ny*unfold;
                float offset=tx-360.f*(t-4.08f);
                float k=sat(1-offset*offset*.00013f);
                float strength=(.89f+.08f*sn(s*31.f-t*3)+.07f*pulse);
                if(j==33||j==60)strength+=.32f;
                goal=rgb(strength*(24+32*k),strength*(82-ty*.24f+12*k),strength*(125+14*k));
            }
            if(finished){
                float amp=1-.11f*leave;
                a=cx+tx*amp;
                b=cy+ty*amp;
                color=goal;
            } else {
            float arc=4*morph*(1-morph);
            float x1=(a-cx)*(1-morph)+tx*morph+arc*56*sn(phase+t);
            float y1=(b-cy)*(1-morph)+ty*morph+arc*42*cs(phase+t);
            float theta=arc*(j<33?.30f:-.48f);
            float amp=1-.11f*leave;
            a=cx+(x1*cs(theta)-y1*sn(theta))*amp;
            b=cy+(x1*sn(theta)+y1*cs(theta))*amp;
            color=mix(color,goal,256*morph);
            }
            }
            star(a,b,color);
            if(j==0||j==27||j==44){
                float extent=(18+126*noise()*noise())*(1+2*spread)*(1-.44f*morph);
                float radius=noise(), f=radius*radius*rim*(1-(j>=33?.93f:.34f)*morph);
                star(a+cs(phase)*extent,b+sn(phase)*extent,mix(0,0x77eaff,(int)(160*f)));
            }
        }
    }
}
#define GW (W/4)
#define GH (H/4)
#ifdef PLATFORM_EFI
static U32 (*blurA)[GW],(*blurB)[GW];
#else
static U32 blurA[GH][GW],blurB[GH][GW];
#endif
static U32 avg5(U32 a,U32 b,U32 c,U32 d,U32 e){
    return (((a&0xfcfcfc)>>2)+((b&0xf8f8f8)>>3)+((c&0xfcfcfc)>>2)+((d&0xf8f8f8)>>3)+((e&0xfcfcfc)>>2));
}
static void bloom(void){
    for(int i=0;i<GH;i++)for(int j=0;j<GW;j++){
        __m128i z=_mm_setzero_si128(),total=z;
        for(int v=0;v<4;v++){
            __m128i c=_mm_loadu_si128((const __m128i *)(field[i*4+v]+4*j));
            total=_mm_add_epi16(total,_mm_add_epi16(_mm_unpacklo_epi8(c,z),_mm_unpackhi_epi8(c,z)));
        }
        total=_mm_add_epi16(total,_mm_srli_si128(total,8));
        blurA[i][j]=(U32)_mm_cvtsi128_si32(_mm_packus_epi16(_mm_srli_epi16(total,3),z));
    }
    for(int k=1;k<=4;k*=2){
        for(int i=0;i<GH;i++)for(int j=8;j<GW-8;j++){
            U32 *p=&blurA[i][j];blurB[i][j]=avg5(p[-k],p[-k*2],p[0],p[k*2],p[k]);
        }
        for(int i=8;i<GH-8;i++)for(int j=0;j<GW;j++){
            blurA[i][j]=avg5(blurB[i-k][j],blurB[i-k*2][j],blurB[i][j],blurB[i+k*2][j],blurB[i+k][j]);
        }
    }
}
static void scene(float t,float choice,int paused,float ending){
    float show=ss((t-.72f)/.88f), alpha=ss((t-1.02f)/.52f);
    for(int y=0;y<H;y++)for(int x=0;x<W;x++)field[y][x]=0;
    knot(t,show,ending);
    bloom();
    int cx=640+(int)(267*show);
    // The radial background only translates horizontally. Reuse it.
#ifndef PLATFORM_EFI
    static U32 bg[H][W+268];
#else
    U32 (*bg)[W+268]=(U32 (*)[W+268])(blurB+GH);
#endif
    static int ready;
    if(!ready){
        for(int y=0;y<H;y++)for(int x=0;x<W+268;x++){
            int dx=x-907,dy=y-350,halo=255-lo((dx*dx+dy*dy)/700,255);
            halo=halo*halo/256;halo=0;
            bg[y][x]=rgb(4+halo/128,8+halo/21,15+halo/11);
        }
        ready=1;
    }
    __m128i even=_mm_set1_epi32(0x00fefefe);
    for(int y=0;y<H;y++){
        for(int x=0;x<W;x+=4){
            __m128i light=_mm_set1_epi32(mix(0,blurA[y/4][x/4],145));
            __m128i c=_mm_loadu_si128((const __m128i *)(field[y]+x));
            __m128i base=_mm_loadu_si128((const __m128i *)(bg[y]+x+907-cx));
            c=_mm_adds_epu8(_mm_and_si128(c,even),_mm_and_si128(light,even));
            c=_mm_adds_epu8(_mm_and_si128(c,even),_mm_and_si128(base,even));
            _mm_storeu_si128((__m128i *)(frame[y]+x),c);
        }
    }
    if(alpha>0){
        int a=256*alpha;
        U32 ice=0x65fce7,white=0xf2f6fc,gray=0x97a7be;
        signature(ice,white,a);
        int xx=97+(int)(-28*(1-alpha));
        label(xx,228,Target,gray,a);
        int cursor=291+(int)(93*choice);
        slash(xx+1,cursor,12,12,5,ice,a);
        slash(xx+13,cursor+12,12,-12,5,ice,a);
        label(xx+48-(int)(43*choice),275,BM,mix(white,0x8292a9,choice*256),a);
        label(xx+5+(int)(43*choice),368,Win,mix(0x8292a9,white,choice*256),a);
        if(!paused){
            label(xx+3,497,Booting,ice,a);
            rect(xx+96,501,204,2,0x293746,a);
            rect(xx+96,501,204*sat((TIMEOUT-t)/3),2,ice,a);
            label(xx+320,496,t<TIMEOUT-2?Sec3:t<TIMEOUT-1?Sec2:Sec1,ice,a);
        }else label(xx+3,497,Paused,ice,a);
        int hy=636;
        for(int i=0;i<2;i++){
            int xx2=99+i*16;
            rect(xx2+5,hy-6,2,13,gray,a);
            int sign=i?-1:1;
            for(int l=0;l<5;l++){
                rect(xx2+5-l,hy+sign*(l-6),2,2,gray,a);
                rect(xx2+5+l,hy+sign*(l-6),2,2,gray,a);
            }
        }
        label(139,hy-7,Choose,gray,a);
        rect(235,hy-6,2,10,gray,a);rect(221,hy+2,15,2,gray,a);
        for(int l=0;l<5;l++){rect(221+l,hy+2-l,2,2,gray,a);rect(221+l,hy+2+l,2,2,gray,a);}
        label(250,hy-6,Go,gray,a);
        label(333,hy-5,Esc,gray,a);label(367,hy-7,Skip,gray,a);
    }
    int gain=256*ss(t/.20f)*(1-ss(ending));
    if(gain<256)for(int y=0;y<H;y++)for(int x=0;x<W;x++)frame[y][x]=mix(0,frame[y][x],gain);
}
