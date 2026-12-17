#include "drama.h"

// Bounded PNG reader for portrait replies. Only 8-bit RGB/RGBA, no external
// codecs. CRC, zlib checksum, dimensions and exact output length are checked.
typedef struct {const U8 *data;int bits,pos;BOOL bad;} Bits;
typedef struct {int count[16],symbol[288];} Codes;
static int bits(Bits *r,int n){
    if(r->bad||r->pos>r->bits-n){r->bad=TRUE;return 0;}
    int value=0;
    for(int j=0;j<n;j++,r->pos++)value|=((r->data[r->pos/8]>>(r->pos&7))&1)<<j;
    return value;
}
static BOOL makeCodes(Codes *c,const int *len,int n){
    memset(c,0,sizeof *c);
    for(int i=0;i<n;i++)c->count[len[i]]++;
    int left=1,at=0;
    for(int k=1;k<=15;k++){
        left=left*2-c->count[k];
        if(left<0)return FALSE;
        for(int j=0;j<n;j++)if(len[j]==k)c->symbol[at++]=j;
    }
    return TRUE;
}
static int readCode(Bits *r,const Codes *c){
    int code=0,first=0,index=0;
    for(int k=1;k<=15;k++){
        code=code*2+bits(r,1);
        if(code-first<c->count[k])return c->symbol[index+code-first];
        first=(first+c->count[k])*2;
        index+=c->count[k];
    }
    r->bad=TRUE;return -1;
}
static BOOL tables(Bits *r,Codes *lit,Codes *dist,int mode){
    int len[320]={0};
    if(mode==1){
        for(int k=0;k<288;k++)len[k]=k<144?8:k<256?9:k<280?7:8;
        for(int k=288;k<320;k++)len[k]=5;
        return makeCodes(lit,len,288)&&makeCodes(dist,len+288,32);
    }
    static const int order[]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    int n=bits(r,5)+257;
    int d=bits(r,5)+1;
    int h=bits(r,4)+4;
    if(n>286)return FALSE;
    for(int i=0;i<h;i++)len[order[i]]=bits(r,3);
    if(!makeCodes(lit,len,19))return FALSE;
    for(int j=0;j<n+d;){
        int a=readCode(r,lit);
        if(r->bad)return FALSE;
        if(a<16){len[j++]=a;continue;}
        if(a==16&&!j)return FALSE;
        int value=a==16?len[j-1]:0;
        int rep=a==16?3+bits(r,2):a==17?3+bits(r,3):11+bits(r,7);
        if(rep>n+d-j)return FALSE;
        while(rep--)len[j++]=value;
    }
    return len[256]&&makeCodes(lit,len,n)&&makeCodes(dist,len+n,d);
}
static U32 big(const U8 *data){
    return ((U32)data[0]<<24)|((U32)data[1]<<16)|((U32)data[2]<<8)|data[3];
}
static BOOL inflate(const U8 *data,int size,U8 *out,int capacity){
    if(size<6||(data[0]&15)!=8||data[0]>120||data[1]&32||((data[0]<<8)+data[1])%31)return FALSE;
    Bits r={data+2,(size-6)*8,0,FALSE};
    int n=0,last,blocks=0;
    Codes literal,dist;
    do{
        if(++blocks>65536)return FALSE;
        last=bits(&r,1);
        int type=bits(&r,2);
        if(type==3||r.bad)return FALSE;
        if(type==0){
            r.pos=(r.pos+7)&~7;
            int length=bits(&r,16);
            if((bits(&r,16)^length)!=65535||length>capacity-n||r.bits-r.pos<length*8)return FALSE;
            memcpy(out+n,r.data+r.pos/8,length);r.pos+=length*8;n+=length;continue;
        }
        if(!tables(&r,&literal,&dist,type))return FALSE;
        for(;;){
            int sym=readCode(&r,&literal);
            if(r.bad||sym>285)return FALSE;
            if(sym==256)break;
            if(sym<256){
                if(n==capacity)return FALSE;
                out[n++]=(U8)sym;continue;
            }
            static const int base[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
            int i=sym-257;
            int count=base[i]+bits(&r,i==28?0:maxI(0,i/4-1));
            int b=readCode(&r,&dist);
            if(r.bad||b>29)return FALSE;
            int more=b/2-1;
            int offset=b<4?b+1:1+((2+(b&1))<<more)+bits(&r,more);
            if(r.bad||offset>n||count>capacity-n)return FALSE;
            while(count--){out[n]=out[n-offset];n++;}
        }
    }while(!last);
    if(n!=capacity||(r.pos+7)/8!=size-6)return FALSE;
    U32 a=1,b=0;
    for(int i=0;i<n;i++){a=(a+out[i])%65521;b=(b+a)%65521;}
    return ((b<<16)|a)==big(data+size-4);
}
static U32 crc(const U8 *data,int n){
    U32 c=~0u;
    while(n--){
        c^=*data++;
        for(int j=0;j<8;j++)c=(c>>1)^((c&1)?0xedb88320u:0);
    }
    return ~c;
}
static int absI(int x){return x<0?-x:x;}
static int paeth(int a,int b,int c){
    int x=absI(b-c),y=absI(a-c),z=absI(a+b-2*c);
    return x<=y&&x<=z?a:y<=z?b:c;
}
static BOOL unfilter(U8 *image,int stride,int rows,int channels){
    for(int y=0;y<rows;y++){
        U8 *row=image+y*stride+1;
        int filter=row[-1];
        if(filter>4)return FALSE;
        if(!filter)continue;
        for(int x=0;x<stride-1;x++){
            int a=x>=channels?row[x-channels]:0;
            int b=y?row[x-stride]:0;
            int c=y&&x>=channels?row[x-stride-channels]:0;
            row[x]=(U8)(row[x]+(filter==1?a:filter==2?b:filter==3?(a+b)/2:paeth(a,b,c)));
        }
    }
    return TRUE;
}
BOOL decodeTexture(const U8 *png,int bytes,U32 *pixels,int resolution){
    if(resolution<PHOTO_SIDE||resolution>1536)return FALSE;
    if(bytes<57||bytes>IMAGE_BYTES||big(png)!=0x89504e47||big(png+4)!=0x0d0a1a0a||
       big(png+8)!=13||big(png+12)!=0x49484452||png[24]!=8||(png[25]!=2&&png[25]!=6)||
       png[26]||png[27]||png[28])return FALSE;
    U32 width=big(png+16),height=big(png+20);
    if(!width||!height||width>4096||height>4096||width*height>8388608)return FALSE;
    int w=(int)width,h=(int)height,c=png[25]==2?3:4,stride=w*c+1;
    U8 *zip=allocate(bytes),*raw=NULL;
    BOOL end=FALSE,ok=FALSE;
    int used=0;
    for(int i=8;i<=bytes-12;){
        U32 n=big(png+i),tag=big(png+i+4);
        if(n>(U32)(bytes-12-i)||crc(png+i+4,4+(int)n)!=big(png+i+8+n))goto done;
        if(tag==0x49444154){
            memcpy(zip+used,png+i+8,n);used+=(int)n;
        }else if(tag==0x49454e44){
            end=n==0&&i==bytes-12;break;
        }else if(i!=8&&!(tag&0x20000000)&&tag!=0x504c5445)goto done;
        i+=12+(int)n;
    }
    if(!end||!used)goto done;
    raw=allocate(h*stride);
    if(!inflate(zip,used,raw,h*stride)||!unfilter(raw,stride,h,c))goto done;
    int side=minI(w,h);
    for(int y=0;y<resolution;y++)for(int x=0;x<resolution;x++){
        int sx=x*side/resolution,sy=y*side/resolution;
        int endX=maxI(sx+1,(x+1)*side/resolution),endY=maxI(sy+1,(y+1)*side/resolution);
        U32 red=0,green=0,blue=0,total=0;
        // Integrate the source area instead of taking a single hair, pore
        // or highlight as a landmark candidate on large headshots.
        for(int j=sy;j<endY;j++)for(int k=sx;k<endX;k++){
            const U8 *q=raw+((h-side)/2+j)*stride+((w-side)/2+k)*c+1;
            U32 value=((U32)q[0]<<16)|((U32)q[1]<<8)|q[2];
            if(c==4&&q[3]<255)value=mixColor(0x818181,value,q[3]);
            red+=value>>16;green+=(value>>8)&255;blue+=value&255;++total;
        }
        pixels[y*resolution+x]=((red/total)<<16)|((green/total)<<8)|(blue/total);
    }
    ok=TRUE;
done:
    release(raw);release(zip);return ok;
}
BOOL decodePortrait(const U8 *png,int bytes,U32 *pixels){
    return decodeTexture(png,bytes,pixels,PHOTO_SIDE);
}
