#include <vector>
#include <array>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <cassert>
#include <cstdint>
#include "scene.h"
using namespace std;
struct Color {float b,g,r;};
static constexpr int nframes=300,tiles=57600,limit=8600;
static U32 pal[256];
static int diff(U32 a,U32 b){
    int db=int(a&255)-int(b&255),dg=int((a>>8)&255)-int((b>>8)&255),dr=int(a>>16)-int(b>>16);
    return dr*dr+dg*dg*2+db*db;
}
static int nearest(U32 x,int k){
    int best=999999,idx=0;
    for(int i=0;i<k;i++){int e=diff(x,pal[i]);if(e<best){best=e;idx=i;}}
    return idx;
}
static U32 color[16777216];
static unsigned char index_of(U32 x){
    if(!color[x])color[x]=1+nearest(x,256);
    return color[x]-1;
}
static void makepal(){
    vector<U32> samples;U32 r=77;
    for(int i=1;i<300;i+=8){
        float t=i/60.f;scene(t,0,0,sat((t-TIMEOUT)/OUTRO));
        for(int j=0;j<4800;j++){
            r=r*1664525u+1013904223u;U32 v=frame[(r>>16)%720][(r&65535)%1280];
            if(j<1600 || (v&255)>30 || ((v>>8)&255)>30)samples.push_back(v);
        }
    }
    U32 bases[]={0x04080e,0,0xf2f6fc,0x65fce7,0x97a7be,0x8292a9,0x293746,0xffffff};
    memcpy(pal,bases,sizeof(bases));
    vector<int> cost(samples.size(),999999);
    for(int k=8;k<256;k++){
        int high=-1;U32 next=0;
        for(size_t i=0;i<samples.size();i++){
            int c=k==8?diff(samples[i],pal[nearest(samples[i],8)]):diff(samples[i],pal[k-1]);
            cost[i]=min(c,cost[i]);if(cost[i]>high){next=samples[i];high=cost[i];}
        }
        pal[k]=next;
    }
    for(int round=0;round<6;round++){
        int acc[256][4]={};
        for(U32 s:samples){
            int *p=acc[nearest(s,256)];p[0]+=s&255;p[1]+=(s>>8)&255;p[2]+=s>>16;p[3]++;
        }
        for(int k=8;k<256;k++)if(acc[k][3]){
            int *p=acc[k],n=p[3];pal[k]=rgb((p[2]+n/2)/n,(p[1]+n/2)/n,(p[0]+n/2)/n);
        }
    }
}
struct Tile{uint16_t pos; U8 ix[16];};
static_assert(sizeof(Tile)==18,"record");
static U32 shown[H][W];
static U32 penalty[tiles];
static void save(int i){
    char name[100];snprintf(name,100,"build/test-%03d.raw",i);
    FILE *f=fopen(name,"wb");fwrite(shown,sizeof(shown),1,f);fwrite(frame,sizeof(frame),1,f);fclose(f);
}
int main(){
    makepal();
    FILE *f=fopen("build/Motion.bin","wb");assert(f);
    fwrite("DLMOTION",1,8,f);fwrite(pal,sizeof(pal),1,f);
    for(auto &row:shown)for(auto &p:row)p=pal[0];
    int peak=0;long total=0;unsigned skipped=0;
    for(int k=0;k<nframes+12;k++){
        bool manual=k>=nframes;
        float t=manual?4.35f:k/60.f;
        scene(t,manual?ss((k-nframes)/11.f):0,manual,sat((t-TIMEOUT)/OUTRO));
        vector<pair<int,int>> order;
        for(int u=0;u<tiles;u++){
            int y=u/80,x=(u%80)*16;
            if(manual&&k!=nframes&&(x<80||x>=576||y<250||y>=460))continue;
            int sum=0,top=0;bool new_indices=false;
            for(int p=0;p<16;p++){
                U32 c=frame[y][x+p];
                if(!manual){
                    if(t<.2f||t>4.60f){
                        float fade=ss(t/.20f)*(1-ss((t-4.6f)/.40f));
                        c=rgb((c>>16)+4*(1-fade),((c>>8)&255)+8*(1-fade),(c&255)+14*(1-fade));
                    }
                    if((c&255)<24 && ((c>>8)&255)<16 && (c>>16)<11)c=pal[0];
                    frame[y][x+p]=c;
                }
                U32 quant=pal[index_of(c)];
                int e=diff(quant,shown[y][x+p]);
                if(e)new_indices=true;
                sum+=e;top=max(e,top);
            }
            if(!manual && (!new_indices || (top<118 && sum<330))){penalty[u]=0;continue;}
            int score=top*3+sum;
            if(!manual && x<528 && y>220 && y<530 && t>=1.0f)score*=4;
            order.push_back({score+(int)penalty[u],u});
        }
        if(!manual&&order.size()>limit){
            nth_element(order.begin(),order.begin()+limit,order.end(),greater<pair<int,int>>());
            for(size_t j=limit;j<order.size();j++)penalty[order[j].second]=min(300000,order[j].first+280);
            order.resize(limit);skipped++;
        }
        sort(order.begin(),order.end(),[](auto &a,auto &b){return a.second<b.second;});
        vector<Tile> changes;
        for(auto slot:order){
            int u=slot.second,y=u/80,x=(u%80)*16;penalty[u]=0;
            Tile rec={};rec.pos=u;bool modified=false;
            for(int j=0;j<16;j++){
                auto &v=shown[y][x+j];
                rec.ix[j]=index_of(frame[y][x+j]);U32 next=pal[rec.ix[j]];
                if(v!=next)modified=true;
                v=next;
            }
            if(modified||manual)changes.push_back(rec);
        }
        U32 n=changes.size();
        if(!manual){peak=max(peak,(int)n);total+=n;}
        fwrite(&n,4,1,f);fwrite(changes.data(),sizeof(Tile),n,f);
        if(k==19||k==43||k==89||k==135||k==185||k==221||k==275||k==300||k==311)save(k);
    }
    printf("peak %d mean %ld limited %d file %ld\n",peak,total/nframes,skipped,ftell(f));fclose(f);
}
