// enc FILE: encode a moving test clip as AVC444 v1 and v2. dec FILE: decode it with many region layouts, print a hash per frame.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <freerdp/codec/h264.h>
#include <freerdp/codec/color.h>
static UINT32 W=640,H=480; static int N=24;
static unsigned long long fnv(const BYTE*p,size_t n){unsigned long long h=1469598103934665603ull;while(n--){h^=*p++;h*=1099511628211ull;}return h;}
static void draw(BYTE*b,int t){for(UINT32 y=0;y<H;y++)for(UINT32 x=0;x<W;x++){BYTE*p=&b[(y*W+x)*4];int c=((x+5*t)/7+(y+3*t)/5)%6;p[0]=c&1?255-t*3:x*255/W;p[1]=c&2?200:y*255/H;p[2]=c&4?255:(x^y)+t;p[3]=0;}}
#define WR(v) fwrite(&(v),sizeof(v),1,f)
#define RD(v) if(fread(&(v),sizeof(v),1,f)!=1){puts("short");return 1;}
int main(int c,char**v){ size_t fsz; BYTE*img; if(c>4){W=atoi(v[3]);H=atoi(v[4]);} if(c>5)N=atoi(v[5]); fsz=(size_t)W*H*4; img=malloc(fsz);
 RECTANGLE_16 full={0,0,W,H};
 if(!strcmp(v[1],"enc")){FILE*f=fopen(v[2],"wb"); for(BYTE ver=1;ver<=2;ver++){H264_CONTEXT*h=h264_context_new(TRUE); h264_context_set_option(h,H264_CONTEXT_OPTION_RATECONTROL,H264_RATECONTROL_CQP);h264_context_set_option(h,H264_CONTEXT_OPTION_QP,24); if(!h||!h264_context_reset(h,W,H))return 1;
   for(int t=0;t<N;t++){draw(img,t);BYTE op=0,*d=0,*a=0;UINT32 dn=0,an=0;RDPGFX_H264_METABLOCK m={0},am={0}; INT32 rc=avc444_compress(h,img,PIXEL_FORMAT_BGRX32,W*4,W,H,ver,&full,&op,&d,&dn,&a,&an,&m,&am); if(rc<0){printf("enc rc %d\n",rc);return 1;} WR(op);WR(dn);WR(an);fwrite(d,1,dn,f);fwrite(a,1,an,f);free_h264_metablock(&m);free_h264_metablock(&am);} h264_context_free(h);} fclose(f);return 0;}
 int reps=c>6?atoi(v[6]):0;
 for(int lay=0;lay<(reps?1:6);lay++){FILE*f=fopen(v[2],"rb"); for(int ver=1;ver<=2;ver++){H264_CONTEXT*h=h264_context_new(FALSE); if(!h||!h264_context_reset(h,W,H))return 1; memset(img,0x55,fsz); struct timespec t0,t1; double cpu=0; int ops[4]={0};
   for(int t=0;t<N;t++){BYTE op;UINT32 dn,an;RD(op)RD(dn)RD(an)BYTE*d=malloc(dn+64),*a=malloc(an+64);if(fread(d,1,dn,f)!=dn||fread(a,1,an,f)!=an)return 1; ops[op&3]++;
     RECTANGLE_16 q[4]={{0,0,W/2,H/2},{W/2,0,W,H/2},{0,H/2,W/2,H},{W/2,H/2,W,H}},s[2]={{32,32,W/2-32,H/2-16},{W/2+16,H/2+32,W-16,H-16}},part={0,0,W/2+48,H},ov[2]={{0,0,W/2+32,H},{W/2,0,W,H}};
     const RECTANGLE_16*r=&full,*ar=&full;UINT32 n=1,m=1; switch(lay){case 1:r=q;n=4;break;case 2:r=q;n=4;ar=q;m=4;break;case 3:r=s;n=2;ar=q;m=4;break;case 4:ar=&part;break;case 5:r=q;n=4;ar=ov;m=2;break;}
     clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t0); INT32 rc=avc444_decompress(h,op,r,n,d,dn,ar,m,a,an,img,PIXEL_FORMAT_BGRX32,W*4,W,H,ver==1?RDPGFX_CODECID_AVC444:RDPGFX_CODECID_AVC444v2); clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t1); if(t>1)cpu+=(t1.tv_sec-t0.tv_sec)*1e3+(t1.tv_nsec-t0.tv_nsec)/1e6;
     if(!reps)printf("layout %d v%d frame %d op %d rc %d %016llx\n",lay,ver,t,op,rc,fnv(img,fsz)); free(d);free(a);}
   if(reps)printf("AVC444v%d %ux%u: %.2f ms CPU per frame incl. software H.264 decode (ops both=%d luma=%d chroma=%d)\n",ver,W,H,cpu/(N-2),ops[0],ops[1],ops[2]); h264_context_free(h);} fclose(f);} return 0;}
