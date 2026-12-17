#include "core.h"

// Baseline 8-bit JPEG, single interleaved 4:4:4 scan, one quantizer.
// The verifier accepts only the precise tables produced by this encoder.
typedef struct { U8 *bytes; int len,cap; U32 bits; int count; } Stream;
static const U8 zig[64]={
    0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,
    12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
    58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
};
static float basis[8][8];
static int quant(int i){return 5+(i%8+i/8)*(i%8+i/8)/7;}
static void byteOut(Stream *s,int v){
    if(s->len<s->cap)s->bytes[s->len]=(U8)v;
    ++s->len;
}
static void word(Stream *s,int v){byteOut(s,v>>8);byteOut(s,v);}
static void bits(Stream *s,int value,int n){
    s->bits=(s->bits<<n)|((U32)value&((1u<<n)-1));
    s->count+=n;
    while(s->count>=8){
        s->count-=8;
        int b=(int)(s->bits>>s->count)&255;
        byteOut(s,b);
        if(b==255)byteOut(s,0);
    }
}
static void jpegHeader(Stream *s,int w,int h){
    word(s,0xffd8);
    word(s,0xffe0);word(s,16);
    const U8 jfif[14]={'J','F','I','F',0,1,1,0,0,1,0,1,0,0};
    for(int i=0;i<14;i++)byteOut(s,jfif[i]);
    word(s,0xffdb);word(s,67);byteOut(s,0);
    for(int i=0;i<64;i++)byteOut(s,quant(zig[i]));
    word(s,0xffc0);word(s,17);byteOut(s,8);word(s,h);word(s,w);byteOut(s,3);
    for(int k=1;k<=3;k++){byteOut(s,k);byteOut(s,17);byteOut(s,0);}
    // Canonical codes: DC length 4. AC EOB 00, ZRL 0100, other codes 80..239.
    word(s,0xffc4);word(s,2+17+12+17+162);
    byteOut(s,0);
    for(int i=1;i<=16;i++)byteOut(s,i==4?12:0);
    for(int i=0;i<12;i++)byteOut(s,i);
    byteOut(s,16);
    for(int i=1;i<=16;i++)byteOut(s,i==8?160:(i==2||i==4));
    byteOut(s,0);byteOut(s,240);
    for(int r=0;r<16;r++)for(int k=1;k<=10;k++)byteOut(s,r*16+k);
    word(s,0xffda);word(s,12);byteOut(s,3);
    for(int k=1;k<=3;k++){byteOut(s,k);byteOut(s,0);}
    byteOut(s,0);byteOut(s,63);byteOut(s,0);
}
static void coefficient(Stream *s,int value,int run){
    int size=0;
    for(int i=value<0?-value:value;i;i>>=1)size++;
    if(run<0)bits(s,size,4);
    else bits(s,80+run*10+size-1,8);
    bits(s,value<0?value-1:value,size);
}
static int blockDCT(Stream *s,const float *samples,int prev){
    float rows[64];
    int level[64];
    for(int y=0;y<8;y++)for(int k=0;k<8;k++){
        float sum=0;
        for(int x=0;x<8;x++)sum+=samples[y*8+x]*basis[k][x];
        rows[y*8+k]=sum;
    }
    for(int y=0;y<8;y++)for(int k=0;k<8;k++){
        float sum=0;
        for(int x=0;x<8;x++)sum+=rows[x*8+k]*basis[y][x];
        float q=sum/(float)quant(y*8+k);
        level[y*8+k]=(int)(q+(q<0?-.5f:.5f));
    }
    coefficient(s,level[0]-prev,-1);
    int run=0;
    for(int i=1;i<64;i++){
        int a=level[zig[i]];
        if(!a){run++;continue;}
        while(run>=16){bits(s,4,4);run-=16;}
        coefficient(s,a,run);run=0;
    }
    if(run)bits(s,0,2);
    return level[0];
}
int jpegEncode(const U32 *pixels,int width,int height,U8 *buffer,int capacity){
    Stream s={buffer,0,capacity,0,0};
    jpegHeader(&s,width,height);
    for(int y=0;y<8;y++)for(int x=0;x<8;x++)
        basis[y][x]=y?.5f*cosine((float)((2*x+1)*y)*PI/16):.35355339f;
    int dc[3]={0};
    for(int y=0;y<height;y+=8)for(int x=0;x<width;x+=8){
        float plane[3][64];
        for(int i=0;i<64;i++){
            U32 p=pixels[minI(height-1,y+i/8)*width+minI(width-1,x+i%8)];
            float r=(float)((p>>16)&255),g=(float)((p>>8)&255),b=(float)(p&255);
            float lum=.299f*r+.587f*g+.114f*b;
            plane[0][i]=lum-128;plane[1][i]=(b-lum)*.564f;plane[2][i]=(r-lum)*.713f;
        }
        for(int k=0;k<3;k++)dc[k]=blockDCT(&s,plane[k],dc[k]);
    }
    if(s.count)bits(&s,255,8-s.count);
    word(&s,0xffd9);
    return s.len>capacity?0:s.len;
}
typedef struct {const U8 *p,*end;int left,b;} Reader;
static int take(Reader *r,int n){
    int v=0;
    while(n--){
        if(!r->left){
            if(r->p>=r->end)return -1;
            r->b=*r->p++;
            if(r->b==255&&(r->p==r->end||*r->p++))return -1;
            r->left=8;
        }
        v=v*2+((r->b>>--r->left)&1);
    }
    return v;
}
BOOL jpegCheck(const U8 *data,int size,int width,int height){
    U8 header[512];
    Stream s={header,0,sizeof header,0,0};jpegHeader(&s,width,height);
    if(size<s.len+2||data[size-2]!=255||data[size-1]!=217)return FALSE;
    for(int i=0;i<s.len;i++)if(data[i]!=header[i])return FALSE;
    Reader rd={data+s.len,data+size-2,0,0};
    int blocks=((width+7)/8)*((height+7)/8)*3;
    for(int i=0;i<blocks;i++){
        int n=take(&rd,4);
        if(n<0||n>11||take(&rd,n)<0)return FALSE;
        int pos=1;
        while(pos<64){
            int prefix=take(&rd,2);
            if(prefix<0)return FALSE;
            if(!prefix)break;
            int suffix=take(&rd,2);
            if(suffix<0)return FALSE;
            int hi=prefix*4+suffix;
            if(hi==4)pos+=16;
            else {
                int lo=take(&rd,4),code=hi*16+lo-80;
                if(lo<0||code<0||code>=160||take(&rd,code%10+1)<0)return FALSE;
                pos+=code/10+1;
            }
        }
        if(pos>64)return FALSE;
    }
    return rd.p==rd.end;
}
