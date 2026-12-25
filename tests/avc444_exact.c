// Every AVC444 post-decode primitive must equal the generic C routine, byte for byte, guard bytes included.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <freerdp/primitives.h>
#include <freerdp/codec/color.h>
static unsigned s=1; static unsigned rnd(void){s=s*1103515245u+12345u;return (s>>12)&0xFFFFF;}
static BYTE* buf(size_t n,int mode){BYTE*b=malloc(n);for(size_t i=0;i<n;i++)b[i]=mode==0?rnd():mode==1?(rnd()&1?255:0):120+rnd()%16;return b;}
int main(int c,char**v){
  int iters=c>1?atoi(v[1]):3000; primitives_t*g=primitives_get_by_type(PRIMITIVES_PURE_SOFT),*o=primitives_get_by_type(PRIMITIVES_ONLY_CPU);
  if(g->YUV444ToRGB_8u_P3AC4R==o->YUV444ToRGB_8u_P3AC4R){puts("no optimised version");return 2;}
  size_t wide=0;
  for(int it=0;it<iters;it++){ s=it*7919+1; int mode=it%3;
    UINT32 W=32*(1+rnd()%10), H=16*(1+rnd()%8), st[3]={W+64*(rnd()%2),W+32*(rnd()%2),W+32*(rnd()%2)};
    size_t n=(size_t)(W+64)*(H+16); BYTE*src[3]={buf(n,mode),buf(n,mode),buf(n,mode)};
    BYTE*d1[3],*d2[3]; UINT32 ds[3]={W+64,W+64,W+64};
    for(int i=0;i<3;i++){d1[i]=buf(n,0);d2[i]=malloc(n);memcpy(d2[i],d1[i],n);}
    RECTANGLE_16 r; int al=it%4?16:1; r.left=(rnd()%W)/al*al; r.top=(rnd()%H)/al*al; r.right=r.left+1+rnd()%(W-r.left); r.bottom=r.top+1+rnd()%(H-r.top);
    if(al==16){r.right=(r.right+15)/16*16;r.bottom=(r.bottom+15)/16*16;} else { r.top&=~1; r.left&=~3; r.bottom=r.top+((r.bottom-r.top+1)&~1); r.right=r.left+((r.right-r.left+3)&~3); if(r.right>W)r.right=W; if(r.bottom>H)r.bottom=H; }
    if((r.right-r.left)>=64)wide++;
    const BYTE*cs[3]={src[0],src[1],src[2]}; const BYTE*nv[2]={src[0],src[1]};
    for(int t=0;t<3;t++){ int a=g->YUV420CombineToYUV444(t,cs,st,W,H,d1,ds,&r),b=o->YUV420CombineToYUV444(t,cs,st,W,H,d2,ds,&r);
      for(int i=0;i<3;i++) if(a!=b||memcmp(d1[i],d2[i],n)){printf("combine type %d plane %d differs, iter %d roi %d,%d-%d,%d\n",t,i,it,r.left,r.top,r.right,r.bottom);return 1;}
      UINT32 ns[2]={st[0],st[1]}; a=g->NV12CombineToYUV444(t,nv,ns,W,H,d1,ds,&r);b=o->NV12CombineToYUV444(t,nv,ns,W,H,d2,ds,&r);
      for(int i=0;i<3;i++) if(a!=b||memcmp(d1[i],d2[i],n)){printf("nv12 type %d plane %d differs, iter %d\n",t,i,it);return 1;} }
    prim_size_t roi={1+rnd()%W,1+rnd()%H}; UINT32 step=4*(W+8); size_t rn=(size_t)step*(H+2); BYTE*p1=buf(rn,0),*p2=malloc(rn); memcpy(p2,p1,rn);
    UINT32 f[]={PIXEL_FORMAT_BGRX32,PIXEL_FORMAT_BGRA32,PIXEL_FORMAT_RGBX32}; 
    if(g->YUV444ToRGB_8u_P3AC4R(cs,ds,p1,step,f[it%3],&roi)!=o->YUV444ToRGB_8u_P3AC4R(cs,ds,p2,step,f[it%3],&roi)||memcmp(p1,p2,rn)){printf("rgb differs iter %d %ux%u\n",it,roi.width,roi.height);return 1;}
    for(int i=0;i<3;i++){free(src[i]);free(d1[i]);free(d2[i]);} free(p1);free(p2);
  }
  // all 2^24 Y/U/V values, unfiltered row
  { UINT32 w=256; BYTE Y[256],U[256],V[256],a[1024],b[1024]; const BYTE*q[3]={Y,U,V}; UINT32 z[3]={256,256,256}; prim_size_t one={w,1}; memset(a,7,1024);memcpy(b,a,1024);
    for(int u=0;u<256;u++)for(int vv=0;vv<256;vv++){for(int y=0;y<256;y++){Y[y]=y;U[y]=u;V[y]=vv;} (void)g->YUV444ToRGB_8u_P3AC4R(q,z,a,1024,PIXEL_FORMAT_BGRX32,&one);(void)o->YUV444ToRGB_8u_P3AC4R(q,z,b,1024,PIXEL_FORMAT_BGRX32,&one); if(memcmp(a,b,1024)){printf("colour u=%d v=%d differs\n",u,vv);return 1;}}}
  printf("ok: %d random regions (%zu wide), all 16777216 colours identical\n",iters,wide); return 0; }
