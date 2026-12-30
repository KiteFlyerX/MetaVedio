#include "mesh.h"
#include "fit.h"

// The archive owns the PNGs. Keep a bounded working set of decoded close-up
// textures. They are never embedded in a Project, undo record or saved file.
// The actor draw is synchronous: a binding lives through submit() only.
enum { TEXTURES=9, MAX_TEXELS=1280 };
typedef struct { U64 id,last; U32 *pixels; int side; U32 *grain; } Cached;
static Cached recent[TEXTURES];
// Low frequency gains in guide coordinates, shared across both texture
// resolutions. The source PNG, analysis pixels and hair remain untouched.
enum { GRID=33, SKIN_GRID=2*GRID-1, PLANE=SKIN_GRID*SKIN_GRID };
typedef struct {
    U64 front,last;
    FaceSet set;
    float *gain[VIEW_TOTAL];
    float eyeGain[GRID*GRID];
    BOOL valid[VIEW_TOTAL];
} Exposure;
static Exposure fields[16];
static U64 serial;
void clearTextureCache(void){
    clearFaceCache();
    for(int i=0;i<TEXTURES;i++){
        release(recent[i].pixels);release(recent[i].grain);
    }
    for(int i=0;i<COUNT(fields);i++)for(int v=0;v<VIEW_TOTAL;v++)release(fields[i].gain[v]);
    memset(recent,0,sizeof recent);
    memset(fields,0,sizeof fields);
    serial=0;
}
// Only close-up projections get this half-resolution map. The
// two slopes and roughness occupy one packed texel, sampled just like RGB.
static U32 *buildGrain(const U32 *src,int side){
    int n=side/2;
    U32 *result=allocate(n*n*sizeof(U32));
    U8 *grey=allocate(n*n);
    for(int y=0;y<n;y++)for(int x=0;x<n;x++){
        const U32 *p=src+2*(y*side+x);
        int sum=0;
        for(int i=0;i<4;i++){
            U32 c=p[(i/2)*side+(i&1)];
            sum+=((c>>16)&255)+2*((c>>8)&255)+(c&255);
        }
        grey[y*n+x]=(U8)((sum+8)>>4);
        result[y*n+x]=0x808080;
    }
    for(int y=3;y<n-3;y++)for(int x=3;x<n-3;x++){
        const U8 *p=grey+y*n+x;
        // A linear illumination ramp has identical slopes at both
        // scales. Suppress strong edges instead of embossing them.
        int a=p[1]-p[-1],b=p[n]-p[-n];
        int u=p[3]-p[-3],v=p[3*n]-p[-3*n];
        float strength=clamp(1-(a*a+b*b)*.0015f,0,1)*clamp(1-(u*u+v*v)*.0006f,0,1);
        int dx=(int)(strength*(3*a-u)*1.95f);
        int dz=(int)(strength*(3*b-v)*1.95f);
        int pore=4*p[0]-p[1]-p[-1]-p[n]-p[-n];
        int rough=(int)(strength*clamp(pore*2.1f,-96,96));
        result[y*n+x]=0x808080+dx*65536+dz*256+rough;
    }
    release(grey);
    return result;
}
static void resolve(Projection *image,U64 id,int mirror,BOOL close,Projection *grain){
    image->pixels=getPhoto(id);
    image->mirror=mirror;
    image->side=PHOTO_SIDE;
    if(!close||!image->pixels)return;
    Cached *slot=recent;
    for(int i=0;i<TEXTURES;i++){
        if(recent[i].id==id){slot=recent+i;break;}
        if(recent[i].last<slot->last)slot=recent+i;
    }
    if(slot->id!=id){
        int bytes;
        const U8 *data=getOriginal(id,&bytes);
        if(!data||bytes<57)return;
        int n=minI(MAX_TEXELS,minI(data[18]*256+data[19],data[22]*256+data[23]));
        if(n<=PHOTO_SIDE)return;
        release(slot->pixels);release(slot->grain);
        *slot=(Cached){0};
        U32 *map=allocate(n*n*sizeof(U32));
        if(!decodeTexture(data,bytes,map,n)){release(map);return;}
        slot->pixels=map;
        slot->side=n;
        slot->id=id;
    }
    slot->last=++serial;
    image->pixels=slot->pixels;
    image->side=slot->side;
    if(grain&&slot->side>=640){
        if(!slot->grain)slot->grain=buildGrain(slot->pixels,slot->side);
        grain->pixels=slot->grain;grain->side=slot->side/2;grain->mirror=mirror;
    }
}
// Guide i addresses the centre of the i-th analysis texel. Clamp to the
// crop, even at a grazing angle or when marks are placed on its boundary.
static U32 raw(const Projection *p,float u,float v){
    int n=p->side;
    float scale=n*(1.f/PHOTO_SIDE);
    float x=clamp((p->mirror?256.f-u:u)*scale-.5f,0,n-1.001f);
    float y=clamp(v*scale-.5f,0,n-1.001f);
    int i=(int)x,j=(int)y,fx=(int)((x-i)*256),fy=(int)((y-j)*256);
    const U32 *src=p->pixels+j*n+i;
    return mixColor(mixColor(src[0],src[1],fx),mixColor(src[n],src[n+1],fx),fy);
}
static float smooth(float x){
    float t=clamp(x,0,1);return t*t*(3-2*t);
}
static int channel(U32 color,int i){return (color>>(16-8*i))&255;}
static float square(float x){return x*x;}
static inline float gainAt(const float *field,int size,float u,float v){
    float scale=(size-1)*(1.f/PHOTO_SIDE);
    float x=clamp(u*scale,0,size-1.001f),y=clamp(v*scale,0,size-1.001f);
    const float *a=field+(int)y*size+(int)x;
    x-=(int)x;y-=(int)y;
    return (a[0]+x*(a[1]-a[0]))*(1-y)+(a[size]+x*(a[size+1]-a[size]))*y;
}
static inline U32 adjust(U32 c,float k){
    // Preserve channel ratios, rolling off the gain before white clips.
    int r=channel(c,0),g=channel(c,1),b=channel(c,2);
    if(k>0)k*=smooth((255-maxI(r,maxI(g,b)))*.015f);
    k+=1;
    return (U32)(r*k+.5f)<<16|(U32)(g*k+.5f)<<8|(U32)(b*k+.5f);
}
// A neutral studio reflection adds nearly the same offset to every
// channel. Removing it as a gain would desaturate the skin and flatten
// the contrast of small freckles caught inside a broad highlight.
static U32 surfaceColor(const Projection *p,float u,float v){
    U32 c=raw(p,u,v);
    float k=gainAt(p->surfaceGain,SKIN_GRID,u,v);
    if(p->veil){
        float white=gainAt(p->veil,SKIN_GRID,u,v);
        if(white>.5f){
            int floor=minI(channel(c,0),minI(channel(c,1),channel(c,2)));
            U32 offset=(U32)(clamp(white,0,.32f*floor)+.5f);
            c-=offset*0x010101u;
        }
    }
    return adjust(c,k);
}
U32 readPortrait(const Projection *p,float u,float v){
    if(!p->gain)return raw(p,u,v);
    // Only the iris locator has a separate, coarse calibration. Lateral
    // views share their public gain with the denser surface estimate.
    if(p->gain==p->surfaceGain)return surfaceColor(p,u,v);
    return adjust(raw(p,u,v),gainAt(p->gain,GRID,u,v));
}
static U32 bilinear(const Projection *p,float u,float v){
    if(!p->surfaceGain)return readPortrait(p,u,v);
    return surfaceColor(p,u,v);
}
// Keep high-frequency pigment on the measured cheek when different
// photos disagree about the lighting. This small guide is built once
// per projection. Never sample geometry-dependent, already lit pixels.
static void diffuseGuide(float *base,Projection p,const float *field){
    p.gain=p.surfaceGain=field;p.veil=field+PLANE;
    float radius=clamp(6*p.scale,2,7);
    for(int y=0;y<SKIN_GRID;y++)for(int x=0;x<SKIN_GRID;x++){
        float sum=0,mass=0;
        for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){
            U32 c=bilinear(&p,4.f*x+radius*i,4.f*y+radius*j);
            int r=channel(c,0),g=channel(c,1),b=channel(c,2);
            if(r<b+5||r>=251||r>2*g||b>g+10||g<22)continue;
            float weight=(float)((i?1:2)*(j?1:2));
            mass+=weight;sum+=weight*(r+2*g+b)*.25f;
        }
        base[y*SKIN_GRID+x]=mass>=9?sum/mass:0;
    }
}
static U32 registeredSkin(U32 front,U32 flank,float a,float b,float amount,BOOL reflected){
    // A large change in hue or a missing band is often hair or an
    // occlusion. Do not brighten it to match the other projection.
    if(a<24||b<24||amount<=0)return flank;
    float trust=smooth(1.27f-6*square(1-b/a));
    int warm=channel(front,0)-channel(front,2);
    int other=channel(flank,0)-channel(flank,2);
    trust*=smooth((warm-5)*.05f)*smooth((other-5)*.05f);
    trust*=smooth(1.35f-square((other-warm)/34.f))*amount;
    if(trust<=0)return flank;
    float luma=.25f*(channel(front,0)+2*channel(front,1)+channel(front,2));
    float side=.25f*(channel(flank,0)+2*channel(flank,1)+channel(flank,2));
    // A single right-facing view cannot establish a matching freckle
    // on the opposite cheek. Carry the front residual there instead.
    float residual=clamp(luma-a,-37,25)-clamp(side-b,-37,25);
    float offset=clamp(a-b,-20,20)*.58f+(reflected?.93f:.51f)*residual;
    int delta=(int)(offset*trust+(offset>=0?.5f:-.5f));
    int r=channel(flank,0),g=channel(flank,1),blue=channel(flank,2);
    delta=limit(delta,-minI(r,minI(g,blue)),255-maxI(r,maxI(g,blue)));
    return flank+delta*0x010101u;
}
typedef struct {float u,v,light,trust,warmth;} Probe;
// Reject clipped highlights, non-skin colours and high contrast edges.
// Sample on the immutable preview so a cut to a close-up cannot rebalance
// the shot. Positions below are in mm from the eye line of each image.
static Probe measure(const Projection *p,float u,float v){
    float sum=0,squares=0,n=0,warmth=0;
    for(int j=-2;j<=2;j++)for(int i=-2;i<=2;i++){
        float x=u+i*2.6f*p->scale,y=v+j*2.6f*p->scale;
        if(x<1||y<1||x>255||y>255)continue;
        U32 c=raw(p,x,y);
        int r=channel(c,0),g=channel(c,1),b=channel(c,2);
        float l=(r+2*g+b)*.25f;
        if(l<24||l>236||r>251||r<b+5||2*r>5*g||r+5<g||b>g+10)continue;
        sum+=l;squares+=l*l;warmth+=r-b;n++;
    }
    if(n<13)return (Probe){u,v,0,0,0};
    float mean=sum/n;
    float trust=smooth((n-12)/10)*smooth(1.23f-(squares/n-mean*mean)/(65+.012f*mean*mean));
    return (Probe){u,v,mean,trust,warmth/sum};
}
// A broad key estimate still leaves white studio reflections on skin.
// Compare smaller patches to neighbouring, already balanced diffuse skin.
// An additive neutral reflection reduces (R-B)/Y, whereas a multiplicative
// shadow approximately preserves it. Reject isolated pigment differences.
// Bake the residual into the gain grid once, without filtering the photo.
static void refineSkin(float *field,const float *broad,Projection p,int view,float center,
                       float tilt,const Probe *probe,int count,float mean){
    Projection patch=p;
    patch.scale*=.48f;
    float radius=36*p.scale,step=(float)PHOTO_SIDE/(SKIN_GRID-1);
    for(int y=0;y<SKIN_GRID;y++)for(int x=0;x<SKIN_GRID;x++){
        float u=x*step,v=y*step;
        float base=gainAt(broad,GRID,u,v);
        float *out=field+y*SKIN_GRID+x;
        *out=base;out[PLANE]=0;
        float dx=(u-center)/p.scale,dy=(v-p.v-(u-center)*tilt)/p.scale;
        float ax=dx<0?-dx:dx;
        float mask=smooth((65-ax)/18)*smooth((dy+60)/16)*smooth((102-dy)/20);
        // Exclude the eye band and moving mouth. Allow the bridge and
        // tip of the nose on the frontal view, away from the nostrils.
        float nose=view==FRONT_REF?smooth((15-ax)/10):0;
        mask*=1-(1-nose)*smooth((dy+36)/14)*smooth((17-dy)/10);
        float mouth=view==FRONT_REF?smooth((40-ax)/14):smooth((dx+4)/18);
        mask*=1-mouth*smooth((dy-37)/12)*smooth((91-dy)/12);
        if(mask<=0)continue;
        Probe here=measure(&patch,u,v);
        if(here.trust<=0||here.light<.60f*mean||here.light>1.52f*mean)continue;
        float total=0,light=0,chroma=0;
        for(int i=0;i<count;i++){
            const Probe *q=probe+i;
            float weight=1-square((q->u-u)/radius)-square((q->v-v)/radius);
            if(weight<=0||q->light<mean*.68f||q->light>mean*1.4f)continue;
            weight=weight*weight*q->trust;
            total+=weight;
            light+=weight*q->light*(1+gainAt(broad,GRID,q->u,q->v));
            chroma+=weight*q->warmth;
        }
        if(total<.12f)continue;
        float diffuse=light/total;
        float loss=1-here.warmth*total/chroma;
        float excess=here.light*(1+base)-diffuse;
        float glare=smooth((loss-.025f)*5)*smooth((excess/diffuse-.025f)*8);
        float same=smooth(1.16f-8*square(loss));
        float support=mask*here.trust*smooth(total*1.35f);
        // Split neutral glare from residual diffuse shading. The second
        // plane is in original image units; bilinear() subtracts it before
        // multiplying by the diffuse gain, independently for each view.
        float white=clamp(.86f*glare*excess,0,29);
        out[PLANE]=support*white/(1+base);
        float residual=.34f*same*(excess-white)/(here.light+6);
        *out=clamp(base-support*clamp(residual,-.060f,.125f),-.245f,.21f);
    }
}
static BOOL estimate(float *skin,Projection p,int view,float tilt,float *reference,float *eyes){
    // The oblique and profile images face right after mirroring. Their
    // unobstructed cheek lies to the left of the nose, not centred on it.
    float center=p.u+(view==FRONT_REF?0:view==SIDE_REF?48:25)*p.scale;
    float step=view==FRONT_REF?16.f:12.f;
    static const int rows[]={-51,-35,21,36,51,73,94};
    Probe probe[COUNT(rows)*6];
    int count=0;
    float weight=0,light=0,left=0,right=0;
    for(int j=0;j<COUNT(rows);j++)for(int i=-5;i<=5;i+=2){
        int y=rows[j];
        if(view==FRONT_REF){
            if(y>=21&&y<=73&&i>=-1&&i<=1)continue; // nose, lips
            if(y>=94&&(i<-3||i>3))continue;
        }else if(i>=3&&y>30&&y<90)continue;
        float u=center+i*.5f*step*p.scale;
        Probe b=measure(&p,u,p.v+y*p.scale+(u-center)*tilt);
        if(!b.trust)continue;
        if(y==21||y==36){
            weight+=b.trust;light+=b.light*b.trust;
            if(i<0)left+=b.trust;else right+=b.trust;
        }
        probe[count++]=b;
    }
    if(weight<3||count<9||(view==FRONT_REF&&(left<1||right<1)))return FALSE;
    float mean=light/weight;
    // Include the forehead and jaw in the neutral tone so the brightest
    // cheek cannot bleach the face. Downweight hair or beard shadows.
    for(int i=0;i<count;i++){
        Probe b=probe[i];
        if(b.light<.68f*mean||b.light>1.4f*mean)continue;
        float q=.32f*b.trust;
        weight+=q;light+=q*b.light;
    }
    mean=light/weight;
    if(view==FRONT_REF)*reference=mean;
    if(mean<.58f*(*reference)||mean>1.64f*(*reference))return FALSE;
    // Fit the studio key from patches at the same height. This avoids
    // mistaking the natural difference between beard and forehead for
    // light. Reject strong local marks and poorly supported pairs.
    float slope=0,spread=0,support=0;
    if(view==FRONT_REF)for(int i=0;i<count;i++){
        Probe a=probe[i];
        if(a.u>=center||a.v>p.v+64*p.scale)continue;
        for(int j=i+1;j<count;j++){
            Probe b=probe[j];
            if(square(a.u+b.u-2*center)>.01f||
               square(b.v-a.v-(b.u-a.u)*tilt)>.01f)continue;
            float distance=(b.u-a.u)/p.scale,delta=b.light-a.light;
            float q=a.trust*b.trust*smooth(1.4f-square(delta/(mean*.53f)));
            slope+=q*distance*delta;
            spread+=q*distance*distance;
            support+=q;
        }
    }
    float confidence=smooth((support-1)*.45f);
    slope=clamp(slope/(spread+64),-.005f*mean,.005f*mean);
    // Smooth only the estimated illumination. The original skin texture,
    // eyebrow, lip and iris detail is never blurred. Weak support fades
    // to an identity transform rather than extrapolating onto the scalp.
    float radius=54*p.scale;
    float *field=allocate(GRID*GRID*sizeof(float));
    for(int y=0;y<GRID;y++)for(int x=0;x<GRID;x++){
        float sum=0,w=0;
        for(int j=0;j<count;j++){
            Probe b=probe[j];
            float a=(x*8-b.u)/radius,d=(y*8-b.v)/radius;
            float fall=1-a*a-d*d;
            if(fall<=0||b.light<mean*.58f||b.light>mean*1.52f)continue;
            float q=fall*fall*fall*b.trust;
            w+=q;sum+=q*b.light;
        }
        // Keep the original contrast calibration for the iris locator.
        // Changing the strength of skin relighting must not move an eye.
        if(eyes){
            float signal=(sum+.32f*mean)/(w+.32f);
            eyes[y*GRID+x]=smooth(w*.82f)*clamp(.75f*(mean-signal)/(signal+8),-.15f,.16f);
        }
        float local=(sum+.21f*mean)/(w+.21f);
        float reliability=smooth(w*.91f);
        float offset=(x*8-center)/p.scale;
        float predicted=mean+slope*clamp(offset,-47,47);
        local+=(predicted-local)*confidence*(1-.48f*reliability);
        float key=.94f*(mean-local)+.82f*(*reference-mean);
        // Fill gaps across the eye band without extending the estimate
        // to the full width of the original portrait.
        float face=smooth((72.f-(offset<0?-offset:offset))*.064f)*
            smooth((y*8-p.v+68*p.scale)/(21*p.scale))*smooth((p.v+103*p.scale-y*8)/(23*p.scale));
        reliability+=confidence*face*(1-reliability);
        field[y*GRID+x]=reliability*clamp(key/(local+6),-.175f,.21f);
    }
    refineSkin(skin,field,p,view,center,tilt,probe,count,mean);
    release(field);
    return TRUE;
}
// Known illumination gradient on a constant skin colour. An uninformative
// neutral image must not acquire a correction in the fallback path.
static BOOL foldTest(void);
static BOOL dermisTest(void);
// The positive horizontal slope of a photo points along decreasing U.
// Rotate it back to head space before projecting it on the key and the
// half vector. Mirroring the source and reflecting a cheek are distinct.
static void flankGrain(const Makeup *m,const Projection *map,float u,float v,float x,int projection,
                       float w,float *slope,float *gloss){
    U32 texel=raw(map,u,v);
    float du=(channel(texel,0)-128)*.0031f*w*(map->mirror?-1.f:1.f);
    float dz=(channel(texel,1)-128)*.0031f*w;
    float dx=0,dy=-du;
    if(!projection){
        du+=m->surface->tilt*dz;
        dx=du*m->surface->cs*(x<0?-1.f:1.f);
        dy=-du*m->surface->sn;
    }
    float hx=m->grain.mirror?-m->halfX:m->halfX;
    *slope+=dx*m->key.x+dy*m->key.y+dz*m->key.z;
    *gloss+=(channel(texel,2)-128)*.009f*w+7*(dx*hx+dy*m->halfY+dz*m->halfZ);
}
static BOOL flankTest(void){
    U32 cheek=0xbb8964,mark=cheek-0x171717u;
    U32 mirrored=registeredSkin(cheek,mark,140,140,1,TRUE);
    U32 own=registeredSkin(mark,cheek,140,140,1,TRUE);
    if(channel(mirrored,1)<134||channel(own,1)>117||
       registeredSkin(cheek,mark,0,140,1,TRUE)!=mark||
       registeredSkin(cheek,0x252423,142,140,1,TRUE)!=0x252423||
       registeredSkin(mark,mark,140,140,1,FALSE)!=mark)return FALSE;
    const U32 pixels[]={0x8a8080,0x8a8080,0x8a8080,0x8a8080};
    Projection grain={pixels,NULL,2,0,0,0,1};
    Makeup m={0};
    m.key=vec(0,1,0);m.halfY=.5f;
    float slope=0,gloss=0;
    flankGrain(&m,&grain,100,100,40,1,1,&slope,&gloss);
    if(slope>-.03f||gloss>-.1f)return FALSE;
    grain.mirror=1;
    flankGrain(&m,&grain,156,100,40,1,1,&slope,&gloss);
    return square(slope)+square(gloss)<.000001f;
}
BOOL exposureTest(void){
    U32 *pixels=allocate(PHOTO_PIXELS*sizeof(U32));
    float *gain=allocate(2*PLANE*sizeof(float));
    Projection p={pixels,NULL,PHOTO_SIDE,0,128,100,1};
    for(int y=0;y<PHOTO_SIDE;y++)for(int x=0;x<PHOTO_SIDE;x++){
        U32 k=limit(126+(x-128)/2,50,190);
        pixels[y*PHOTO_SIDE+x]=((k+30)<<16)|(k<<8)|(k-14);
    }
    float reference=0;
    BOOL ok=estimate(gain,p,FRONT_REF,0,&reference,NULL);
    p.gain=p.surfaceGain=gain;p.veil=gain+PLANE;
    int left=channel(readPortrait(&p,96,128),1),right=channel(readPortrait(&p,160,128),1);
    ok=ok&&left>110&&right<142&&right-left<11&&left<=right;
    // A mirrored light must produce a mirrored correction.
    p.mirror=1;
    ok=ok&&estimate(gain,p,FRONT_REF,0,&reference,NULL);
    int reversed=channel(readPortrait(&p,96,128),1)-channel(readPortrait(&p,160,128),1);
    ok=ok&&reversed>=0&&reversed<11;
    p.mirror=0;
    // A linear ramp has zero residual. A small recess must instead
    // produce opposite slopes along both of its axes.
    for(int y=128;y<130;y++)for(int x=128;x<130;x++)pixels[y*PHOTO_SIDE+x]-=0x0a0a0a;
    U32 *test=buildGrain(pixels,PHOTO_SIDE);
    int stride=PHOTO_SIDE/2,c=(stride+1)*64;
    ok=ok&&test[c-16]==0x808080&&test[c+16]==0x808080&&channel(test[c],2)<128&&
        channel(test[c-1],0)<128&&channel(test[c+1],0)>128&&
        channel(test[c-stride],1)<128&&channel(test[c+stride],1)>128;
    release(test);
    // Put a neutral studio reflection between the two cheek probes.
    // Flatten its broad excess while retaining the fine pigment mark
    // and the original eye locator's independent luminance signal.
    float *eyes=allocate(GRID*GRID*sizeof(float));
    p.gain=eyes;
    for(int i=0;i<PHOTO_PIXELS;i++)pixels[i]=0xb98565;
    ok=ok&&estimate(gain,p,FRONT_REF,0,&reference,eyes);
    for(int i=0;i<2*PLANE;i++)if(square(gain[i])>1.e-8f)ok=FALSE;
    for(int y=122;y<134;y++)for(int x=122;x<134;x++)pixels[y*PHOTO_SIDE+x]+=0x222222;
    pixels[128*PHOTO_SIDE+128]-=0x0a0a0a;
    if(!estimate(gain,p,FRONT_REF,0,&reference,eyes))ok=FALSE;
    int hot=channel(readPortrait(&p,129.5f,128.5f),1);
    U32 clean=bilinear(&p,129.5f,128.5f);
    int balanced=channel(clean,1);
    int mark=channel(bilinear(&p,128.5f,128.5f),1);
    int chroma=channel(clean,0)-channel(clean,2);
    ok=ok&&hot==167&&balanced>=133&&balanced<=157&&balanced-mark>=8&&
        chroma>=78&&chroma<=86&&gainAt(p.veil,SKIN_GRID,129.5f,128.5f)>5&&
        bilinear(&p,96,128)==0xb98565;
    pixels[128*PHOTO_SIDE+128]=0;
    ok=ok&&bilinear(&p,128.5f,128.5f)==0;
    WCHAR line[120];
    wsprintfW(line,L"Skin exposure: studio excess %d to %d, detail contrast %d/10, chroma %d/84\r\n",
        hot-133,balanced-133,balanced-mark,chroma);
    logLine(line);
    p.gain=NULL;release(eyes);
    memset(pixels,0,PHOTO_PIXELS*sizeof(U32));
    ok=ok&&!estimate(gain,p,FRONT_REF,0,&reference,NULL);
    release(pixels);release(gain);return ok&&foldTest()&&dermisTest()&&flankTest();
}
static void separate(Makeup *m){
    Exposure *slot=fields;
    BOOL found=FALSE;
    for(int i=0;i<COUNT(fields);i++){
        Exposure *e=fields+i;
        if(e->front==m->frontId){
            U32 k=0;
            const U8 *a=(const U8 *)&e->set,*b=(const U8 *)m->source;
            while(k<sizeof e->set&&a[k]==b[k])k++;
            if(k==sizeof e->set){slot=e;found=TRUE;break;}
        }
        if(e->last<slot->last)slot=e;
    }
    if(!found){
        slot->front=m->frontId;
        slot->set=*m->source;
        float reference=0;
        for(int v=0;v<VIEW_TOTAL;v++){
            Projection p=m->map[v];
            p.pixels=getPhoto(v==FRONT_REF?m->frontId:v==OBLIQUE_REF?slot->set.oblique:slot->set.side);
            p.side=PHOTO_SIDE;
            // Grow only for views actually supplied. On eviction keep the
            // storage and completely refill the field for its new owner.
            slot->valid[v]=FALSE;
            if(!m->map[v].pixels||!p.pixels||(v!=FRONT_REF&&!slot->valid[0]))continue;
            if(!slot->gain[v])slot->gain[v]=allocate(3*PLANE*sizeof(float));
            slot->valid[v]=estimate(slot->gain[v],p,v,v==FRONT_REF?m->tilt:0,&reference,
                                    v==FRONT_REF?slot->eyeGain:NULL);
            if(slot->valid[v])diffuseGuide(slot->gain[v]+2*PLANE,p,slot->gain[v]);
        }
    }
    slot->last=++serial;
    for(int v=0;v<VIEW_TOTAL;v++)if(slot->valid[v]){
        m->map[v].surfaceGain=slot->gain[v];
        m->map[v].veil=slot->gain[v]+PLANE;
        m->map[v].baseLight=slot->gain[v]+2*PLANE;
        m->map[v].gain=v==FRONT_REF?slot->eyeGain:slot->gain[v];
    }
}
static U32 tint(const Makeup *m,U32 c){
    U32 result=0;
    for(int i=0;i<3;i++)result=result*256+minI(255,(int)(channel(c,i)*m->skinGain[i]+.5f));
    return result;
}
BOOL bindMakeup(Makeup *out,const Project *p,int i,float pixels){
    const FaceSet *set=&p->faces[i];
    const Profile *actor=p->profiles+i;
    const Guides *g=set->guides;
    if(!actor->photo||!g->enabled||!guidesPlausible(g,FRONT_REF))return FALSE;
    memset(out,0,sizeof *out);
    out->hairGuide=getPhoto(actor->photo);
    out->source=set;
    out->frontId=actor->photo;
    for(int v=0;v<VIEW_TOTAL;v++){
        if(g[v].enabled&&guidesPlausible(g+v,v))
            resolve(&out->map[v],referenceId(p,i,v),g[v].mirror,pixels>=110,
                pixels<=156?NULL:v==FRONT_REF?&out->grain:&out->lateralGrain[v-1]);
    }
    Projection *a=out->map;
    out->grainWeight=smooth((pixels-156)/198);
    if(!a->pixels)return FALSE;
    const Features *f=&set->features;
    out->eye=f->eyeZ?(float)f->eyeZ:111;
    out->nose=f->noseZ?(float)f->noseZ:76;
    out->mouth=f->lipZ?(float)f->lipZ:43;
    const Mark *m=g[0].point;
    a->u=(m[0].x+m[1].x+1)*.5f;
    a->v=(m[0].y+m[1].y+1)*.5f;
    a->scale=(m[11].y+.5f-a->v)/(out->eye+3);
    out->span=(m[3].x-m[2].x)/136.f;
    float stature=actor->shape.height?actor->shape.height/180.f:(p->obj[i].appearance?.949f:1);
    float width=actor->shape.face?actor->shape.face*.01f:1;
    out->length=stature*(out->eye+3);
    // Undo the actor's non-uniform head scale at the pupils. Ease back
    // towards the measured cheek width before reaching the temples.
    int pupilDistance=m[1].x-m[0].x,cheek=m[3].x-m[2].x;
    int autoEyes=limit((pupilDistance*218+cheek/2)/cheek,90,110);
    float eyeEdit=actor->shape.eyes?(float)autoEyes/actor->shape.eyes:1;
    out->eyeSpan=clamp(a->scale*width/stature*1.036f,out->span*.86f,out->span*1.16f)*eyeEdit;
    out->eyeCenter=clamp(.5f*pupilDistance/out->eyeSpan,22,39);
    out->tilt=(float)(m[1].y-m[0].y)/(m[1].x-m[0].x);
    out->sweep=a->u-m[2].x<m[3].x-a->u?1.f:-1.f;
    out->cropped=!p->obj[i].appearance;
    if(out->cropped)out->span=clamp(out->span,a->scale*.93f,a->scale*1.13f);
    out->noseV=m[6].y+.5f;
    out->lipV=(m[9].y+m[10].y+1)*.5f;
    if(a[1].pixels){
        const Mark *q=g[1].point;
        a[1].v=(q[0].y+q[1].y+1)*.5f;
        a[1].scale=clamp((q[1].x-q[0].x)/48.f,.8f*a->scale,1.2f*a->scale);
        a[1].u=(q[0].x+q[1].x+1)*.5f-42*a[1].scale;
    }
    if(a[2].pixels){
        const Mark *q=g[2].point;
        a[2].v=q[0].y+.5f;
        a[2].scale=(q[4].y-q[0].y)/(out->eye+3);
        a[2].u=q[1].x+.5f-110*a[2].scale;
        if(traceProfile(getPhoto(set->side),g+2,&out->trace)){
            float distance=out->eye+3;
            out->nose=clamp(out->eye-distance*out->trace.tip,60,88);
            // Front chin detection follows the shadow transition slightly
            // inside the contour. Allow one analysis texel of clearance.
            // A deep lower-lip shadow in profile can conceal the actual
            // seam. Bound the displacement it can introduce from below.
            float front=(out->lipV-a->v)/(a->scale+1.f/distance);
            float profile=distance*out->trace.seam;
            float seam=front+clamp(.54f*(profile-front),-4.f,1.45f);
            out->mouth=clamp(out->eye-seam,33,52);
            int d=out->trace.rows;
            int projection=((q[1].x-q[0].x)*110+d/2)/d;
            int estimated=limit(100+3*(projection-18),80,120);
            out->noseAdjust=((actor->shape.nose?actor->shape.nose:100)-estimated)*.17f;
            out->chinAdjust=(float)(f->chinOffset-limit(6+(q[3].x-q[2].x)*108/d,-8,8));
            // The darkest frontal row is below the tip (nostrils). Place
            // the highlight above it while retaining manually set anchors.
            out->noseV+=clamp(a->v+a->scale*(out->eye-out->nose)-out->noseV,-4,4);
        }
    }
    // Preserve director-specified colours. Small deviations from the
    // estimated cheek tone should retain the original colour response.
    Projection preview=*a;
    preview.pixels=out->hairGuide;preview.side=PHOTO_SIDE;
    U32 reference=mixColor(raw(&preview,m[0].x+.5f,a->v+27*a->scale),
        raw(&preview,m[1].x+.5f,a->v+27*a->scale),128);
    out->skin=actor->shape.skin?actor->shape.skin:reference;
    out->hair=actor->shape.hair?actor->shape.hair:0x362522;
    separate(out);
    for(int k=0;k<3;k++){
        int delta=channel(out->skin,k)-channel(reference,k);
        out->skinGain[k]=1+clamp((delta-clamp((float)delta,-14,14))/(channel(reference,k)+20.f),-.65f,1.35f);
    }
    return TRUE;
}
void frontUV(const Makeup *m,float x,float z,float *outU,float *outV){
    const Projection *a=m->map;
    float ax=x<0?-x:x;
    float wEye=smooth((62-ax)*.05f)*smooth((61-((z>m->eye)?z-m->eye:m->eye-z))*.035f);
    float u=a->u-x*(m->span+wEye*(m->eyeSpan-m->span));
    float v=a->v+(m->eye-z)*a->scale;
    float dv=m->noseV-a->v-(m->eye-m->nose)*a->scale;
    float dl=m->lipV-a->v-(m->eye-m->mouth)*a->scale;
    if(z>=m->nose)v+=dv*smooth((m->eye-z)/(m->eye-m->nose));
    else v+=(dv+(dl-dv)*smooth((m->nose-z)/(m->nose-m->mouth)))*smooth((z+3)/(m->mouth+3));
    v+=(u-a->u)*m->tilt;
    // Gradual transition into the root band. Leave all measured facial
    // anchors (including the eyebrows) in the original frontal projection.
    v-=smooth((z-m->eye-30)*.035f)*(m->cropped?1.45f:2.25f);
    *outU=u;*outV=v;
}
// Opposing slopes of a small compressed fold. Their integral is zero:
// changing the key swaps the light and dark banks, without painting
// a dark line into the actor's pigment. Distances in rest-space mm.
static float foldSlope(float d){
    return d/square(1+d*d);
}
static void skinFolds(const Makeup *m,float x,float y,float z,float *diffuse,float *specular){
    float h=z-m->eye,ax=x<0?-x:x;
    if(h>55||ax>62||y<=26||z<m->mouth-8)return;
    Vec strain=m->crease[x>0];
    float sx=0,sz=0;
    // Compression beside the mobile upper lip buckles the superficial
    // layer along the alar base. The outer bank follows the cheek, not
    // a screen-space line. Unloaded and stretching tissue stays flat.
    if(m->pads&&z<m->nose+4&&ax>12&&ax<45){
        float pressure=samplePad(m->pads,x,z).compression;
        if(pressure>0){
            float wing=m->source?clamp((float)m->source->features.wing,12,21):16;
            float height=clamp(m->nose-m->mouth+12,25,62);
            float t=clamp((m->nose+4-z)/height,0,1);
            float width=clamp(m->lipWidth+4-wing,6,21);
            float d=ax-wing-1-width*t*(2-t);
            float w=smooth(t*5)*smooth((1-t)*3)*smooth((ax-12)/4)*smooth((45-ax)/5);
            sx=w*clamp(pressure*8,0,1)*(.45f*foldSlope(.65f*d)+.19f*foldSlope(d-2.3f));
            sz=sx*2*width*(1-t)/height;
        }
    }
    if(h>21&&strain.x>0){
        float pressure=strain.x*smooth((49-ax)/15)*smooth((h-21)/7)*smooth((55-h)/7);
        float t=h+.0026f*x*x-.029f*x;
        sz=pressure*(.39f*foldSlope((t-33)*.85f)+.24f*foldSlope(t-40));
    }
    if(ax<15&&h>3&&h<36&&strain.y>0){
        float pressure=strain.y*smooth((h-3)/9)*smooth((36-h)/12)*smooth((15-ax)/6)*smooth(ax/3);
        sx=pressure*.42f*foldSlope(ax-3.2f-.16f*h);
        sz-=.16f*sx;
    }
    float corner=ax-m->eyeCenter-12;
    if(corner>0&&corner<20&&h<12&&strain.z>0){
        float pressure=strain.z*smooth(corner/5)*smooth((20-corner)/9)*smooth((h+18)/6)*smooth((12-h)/5);
        float upper=.23f*foldSlope(1.3f*(h-.22f*corner));
        float lower=.36f*foldSlope(1.15f*(h+2+.38f*corner));
        sx=pressure*(.38f*lower-.22f*upper);
        sz=pressure*(upper+lower);
    }
    float strength=smooth((y-26)/17);
    sx*=strength*((x<0)!=m->grain.mirror?-1.f:1.f);
    sz*=strength;
    *diffuse-=sx*m->lightX+sz*m->lightZ;
    *specular*=clamp(1-5*(sx*m->halfX+sz*m->halfZ),.45f,1.6f);
}
static BOOL foldTest(void){
    Makeup m={0};
    m.eye=110;m.eyeCenter=31;m.lightZ=m.halfZ=1;
    float neutral=0,gloss=.2f;
    skinFolds(&m,16,62,144,&neutral,&gloss);
    if(neutral!=0||gloss!=.2f)return FALSE;
    m.crease[1]=vec(1,1,1);
    float lit=0,dark=0;
    skinFolds(&m,16,62,144,&lit,&gloss);
    if(lit>=-.04f||gloss>=.2f)return FALSE;
    m.lightZ=-1;
    skinFolds(&m,16,62,144,&dark,&gloss);
    if(lit!=-dark)return FALSE;
    skinFolds(&m,-16,62,144,&neutral,&gloss);
    skinFolds(&m,31,62,110,&neutral,&gloss);
    if(neutral!=0)return FALSE;
    m.lightZ=0;m.lightX=1;
    skinFolds(&m,7,62,126,&neutral,&gloss);
    if(neutral>=-.04f)return FALSE;
    float rim=0;
    m.lightZ=1;
    skinFolds(&m,50,50,106,&rim,&gloss);
    if(rim>=-.02f)return FALSE;
    static CheekField cheek;
    cheek.rowsPerMM=.125f;
    m.pads=&cheek;m.nose=70;m.mouth=42;m.lipWidth=24;
    m.halfX=1;m.halfZ=m.lightZ=0;
    for(int i=0;i<PAD_N;i++)cheek.sample[i].compression=i%PAD_U>PAD_U/2?.14f:0;
    float one=0,other=0,reversed=0,highlight=.2f;
    skinFolds(&m,27,54,54,&one,&highlight);
    skinFolds(&m,-27,54,54,&other,&gloss);
    m.lightX=-1;
    skinFolds(&m,27,54,54,&reversed,&gloss);
    if(one>=-.03f||one!=-reversed||highlight>=.2f||other)return FALSE;
    for(int i=0;i<PAD_N;i++)cheek.sample[i].compression=-.14f;
    skinFolds(&m,27,54,54,&other,&gloss);
    return other==0;
}
// Optical response in the actor's neutral frame, after the different
// portrait projections have been blended. Apply only pointwise changes:
// no skin-colour samples can leak across a mole, eyebrow or lip boundary.
static U32 dermis(const Makeup *m,U32 c,float x,float y,float z,float *specular){
    float h=z-m->eye,ax=x<0?-x:x;
    if(ax>=66||y<=23||h>=64||z<=m->mouth-12)return c;
    int r=channel(c,0),g=channel(c,1),b=channel(c,2);
    float tissue=smooth((g-.28f*channel(m->skin,1))*.031f)*smooth((r-b-4)*.054f);
    tissue*=smooth((y-23)/17)*smooth((66-ax)/14)*smooth((64-h)/14)*smooth((z-m->mouth+12)/9);
    float orbit=square((ax-m->eyeCenter)/22)+square(h/12);
    tissue*=smooth((orbit-.82f)*2.2f);
    tissue*=1-smooth((m->lipWidth+10-ax)/9)*smooth((196-square(z-m->mouth))/120);
    if(tissue<=0)return c;
    float cheek=smooth(1-square((ax-m->eyeCenter-3)/31)-square((h+29)/25));
    float nose=smooth(1-square(ax/18)-square((z-m->nose)/26));
    float brow=smooth(1-square(ax/47)-square((h-37)/25));
    // The cheek has a broad, matte response. Keep more of the narrow
    // specular lobe on the bridge and centre of the forehead.
    *specular*=1+tissue*(.14f*nose+.07f*brow-.35f*cheek-.095f);
    // Approximate capillary blanching just below a contracting eyelid
    // and a slight increase in colour immediately below that band.
    float pad=smooth(1-square((ax-m->eyeCenter)/24)-square((h+16)/11));
    float load=m->crease[x>0].z;
    float blood=tissue*((.69f+.31f*load)*cheek+.38f*nose-.87f*pad*load);
    int red=limit((int)(r+1.8f*blood+.5f),0,255);
    int green=limit((int)(g-3.2f*blood+.5f),0,255);
    int blue=limit((int)(b-4.4f*blood+.5f),0,255);
    return (U32)(red<<16|green<<8|blue);
}
static BOOL dermisTest(void){
    Makeup m={0};
    m.eye=110;m.eyeCenter=31;m.nose=76;m.mouth=43;m.lipWidth=26;m.skin=0xb98565;
    float cheek=.5f,nose=.5f,guard=.5f;
    U32 rest=dermis(&m,m.skin,34,67,81,&cheek);
    U32 spot=dermis(&m,m.skin-0x101010,34,67,81,&guard);
    dermis(&m,m.skin,0,85,76,&nose);
    if(cheek>=.34f||nose<=.5f||rest-spot!=0x101010u)return FALSE;
    guard=.5f;
    if(dermis(&m,m.skin,31,67,110,&guard)!=m.skin||dermis(&m,m.skin,10,76,43,&guard)!=m.skin||
       dermis(&m,0x25130b,34,67,81,&guard)!=0x25130b||guard!=.5f)return FALSE;
    U32 freePad=dermis(&m,m.skin,31,67,94,&guard);
    m.crease[1].z=1;
    U32 pressed=dermis(&m,m.skin,31,67,94,&guard);
    return channel(pressed,1)>channel(freePad,1)&&dermis(&m,m.skin,-31,67,94,&guard)==freePad;
}
// The face, ear and scalp use the neutral local head frame (mm). The nape
// and neck use coordinates along their own surfaces. The frontal portrait
// anchors the features and facial marks throughout the shot.
U32 sampleMakeup(const Makeup *m,int part,float x,float y,float z,float *diffuse,float *specular){
    if(part==JUNCTION_MAP)return shadeCervical(m,x,y,z,diffuse);
    const Projection *a=m->map,*ob=a+1,*side=a+2;
    float ax=x<0?-x:x;
    if(part==NECK_MAP){
        // A broad jaw shadow and paired sternocleidomastoid ridges.
        // Only the sheltered front picks up colour below the chin.
        // A side projection here would stamp a second jaw on the neck.
        float h=clamp((z-1535)*.016f,0,1);
        float muscle=ax-.47f-.46f*h;
        float ridge=1/(1+47*muscle*muscle);
        float jaw=smooth((z-1535+14*y)*.026f);
        float nape=smooth((z-1544+17*y)*.039f)*smooth((.6f-y)*1.1f);
        float fold=1/(1+85*(muscle+.22f)*(muscle+.22f));
        float roll=smooth((1547-z-10*y)*.060f);
        float plane=z+4*y-6*x*x;
        float tendon=1/(1+94*square(ax-.33f-.009f*(z-1533)));
        float groove=1/(1+square((plane-1533)*.42f));
        float under=smooth((plane-1540+17*y)*.033f);
        float contact=smooth((1527-z)*.094f);
        float occlusion=21+43*jaw+7*y+24*fold-21*ridge+18*nape+12*roll;
        occlusion+=31*under+35*contact+13*groove-19*tendon;
        if(diffuse)*diffuse+=.16f*tendon-.17f*groove-.28f*under;
        U32 shade=mixColor(m->skin,0x361d17,(int)occlusion);
        if(y>.35f){
            float row=17-.33f*(z-1538);
            U32 c=tint(m,bilinear(a,a->u-34*x*m->span,a->v+(m->eye+row)*a->scale));
            float clean=smooth((channel(c,1)-.43f*channel(m->skin,1))*.026f);
            clean*=smooth((channel(c,0)-channel(c,2)-6)*.026f);
            shade=mixColor(shade,c,(int)(77*clean*smooth((y-.35f)*1.75f)));
        }
        return materialColor(PORE,shade,(int)(x*136+y*63+z*.7f)&511,(int)(z*3+x*38)&511);
    }
    if(part==LOCK_MAP){
        if(z<-.5f){
            // Variation follows the individual fibre through a turn.
            // Use the same diffuse response as the photographed base.
            U32 dark=mixColor(m->hair,0x080506,66);
            U32 sheen=mixColor(m->hair,0xb08f72,42);
            return mixColor(dark,sheen,(int)(240*x*(.73f+.27f*smooth(y*3))));
        }
        U32 col;
        if(side->pixels)col=raw(side,side->u-(104-x*51)*side->scale,
            side->v+(-44+193*y)*side->scale);
        else col=raw(a,a->u-m->sweep*(60+17*x)*a->scale,
            a->v+(-17+101*y)*a->scale);
        float w=smooth((channel(m->hair,1)+68-channel(col,1))*.025f);
        U32 base=mixColor(m->hair,col,(int)(w*224));
        float sheen=sine(97*x+.7f*sine(y*4))+sine(211*x+3*y);
        return mixColor(base,0x9c7055,(int)(9+4*sheen));
    }
    if(part==EAR_MAP){
        // Parametric coordinates across the pinna let the helix curl
        // without stretching a single photographic column over the lobe.
        float column=-23+15*y*(1+.12f*z)-5.8f*z;
        float row=23.f-27.3f*z;
        float tilt=smooth((m->profile-.4f)*1.8f);
        column+=tilt*(10-.76f*x-7*y);
        U32 source=bilinear(side,side->u+column*side->scale,side->v+row*side->scale);
        float warmth=smooth((channel(source,0)-channel(source,2)+4)*.021f);
        float edge=smooth((x+2)*.16f);
        U32 flesh=mixColor(m->skin,0x763423,35);
        return mixColor(flesh,tint(m,source),(int)(warmth*edge*235));
    }
    if(part==ROOT_MAP){
        // Hair coordinates include the offset towards the denser roots.
        // A projection below the hairline can contain bare skin. Sample
        // only dark strands there, never paint skin-coloured fibres.
        float u=a->u-x*m->span;
        float v=a->v+(m->eye-z-4)*a->scale;
        U32 source=raw(a,u,v);
        float hair=smooth((channel(m->hair,1)+39-channel(source,1))*.029f);
        return mixColor(m->hair,source,(int)(172*hair));
    }
    if(part==HAIR_MAP){
        float reach=clamp(m->span*1.06f,.27f,1.25f);
        float u=a->u-x*reach*.974f;
        float v=a->v+(m->eye-z-4)*a->scale*.967f;
        U32 c=raw(a,u,v);
        int g=channel(m->hair,1);
        float front=smooth((y+29)*.019f)*smooth((g+76-channel(c,1))*.026f);
        U32 back=m->hair;
        if(side->pixels){
            float lateral=y+18*smooth((-y-40)*.016f);
            U32 b=raw(side,side->u+lateral*side->scale*(m->cropped?.88f:.94f),
                side->v+(m->eye-z)*side->scale*(m->cropped?.87f:.95f));
            back=mixColor(m->hair,b,(int)(248*smooth((g+68-channel(b,1))*.027f)));
            front*=.35f+.65f*smooth((m->profile-.08f)*1.75f);
        }
        return mixColor(back,c,(int)(front*248));
    }
    float u,v;frontUV(m,x,z,&u,&v);
    U32 neutral=bilinear(a,u,v),central=neutral;
    if(diffuse&&specular&&part==FACE_MAP&&m->grainWeight>0)skinFolds(m,x,y,z,diffuse,specular);
    float grainBlend=0;
    if(diffuse&&specular&&m->grain.pixels&&part==FACE_MAP&&y>38&&ax<56&&z>8&&z<m->eye+62){
        float lid=z-m->eye,lip=z-m->mouth;
        float guard=1-smooth((ax-3)*.22f)*smooth((55-ax)*.17f)*
            smooth((lid+20)*.135f)*smooth((34-lid)*.145f);
        guard*=1-smooth((34-ax)*.117f)*smooth((497-lip*lip)*.004f);
        float skin=smooth((channel(central,0)-channel(central,2)-9)*.031f);
        skin*=smooth((channel(central,1)-.32f*channel(m->skin,1))*.035f);
        float w=m->grainWeight*guard*skin*smooth((56-ax)*.065f)*smooth((y-38)*.054f);
        w*=smooth((z-8)*.08f)*smooth((m->eye+62-z)*.075f);
        grainBlend=w;
    }
    float outer=smooth((ax-45)*.060f)*smooth((61-y)*.063f);
    float edge=smooth((39-y)*.047f);
    if(ob->pixels&&m->surface&&m->surface->yaw){
        // A projected jaw can sample beyond the front silhouette and
        // land on the model's hair. Prefer the unobstructed cheek there.
        float jaw=smooth((66-z)*.037f);
        float cheek=smooth((ax-40+14*jaw)*.057f)*smooth((71-y)*.056f);
        outer+=cheek*(1-outer);
        if(z<74&&ax>28){
            float shadow=smooth((.61f*channel(m->skin,1)-channel(central,1))*.04f);
            outer+=shadow*(1-outer)*smooth((ax-28)*.11f);
        }
    }
    if(!ob->pixels&&side->pixels){
        float lower=smooth((77-z)*.024f);
        outer=smooth((ax-37+8*lower)*.062f)*smooth((83-y)*.051f);
    }
    float slope=0,gloss=0;
    if(outer>0||edge>0){
        U32 lateral=m->skin;
        const FaceSurface *s=m->surface;
        float su=0,sv=0;
        int projection=-1;
        if(ob->pixels&&s&&s->yaw){
            // Use the same observed camera and physical scale for geometry
            // and texture. Keep the eye and moving lips anchored in front.
            obliqueUV(s,m->length,ax,y,(m->eye-z)/(m->eye+3),&su,&sv);
            lateral=bilinear(ob,su,sv);
            projection=0;
        }else if(ob->pixels)lateral=bilinear(ob,ob->u+(.62f*y-.785f*ax)*ob->scale,
            ob->v+(m->eye-z)*ob->scale);
        if(!ob->pixels&&side->pixels){
            // Keep the outer canthus from being projected twice.
            float guard=smooth((z-m->eye+24)*.075f)*smooth((m->eye+24-z)*.09f);
            float temple=y+12-guard*clamp(.54f*(y-26),0,20);
            sv=side->v+(m->eye-z)*side->scale;
            if(s)sv+=registrationShift(s,SIDE_REF,(m->eye-z)/(m->eye+3));
            su=side->u+temple*side->scale;
            lateral=bilinear(side,su,sv);
            projection=1;
            // At a grazing angle the canthus guard squeezes several
            // millimetres onto one column. Widen its horizontal footprint.
            if(guard>0){
                float reach=2.4f*guard*side->scale;
                U32 pair=mixColor(bilinear(side,su-reach,sv),bilinear(side,su+reach,sv),128);
                lateral=mixColor(lateral,pair,(int)(140*guard));
            }
        }
        if(projection>=0&&outer>0&&edge<1&&part==FACE_MAP){
            float h=m->eye-z;
            float skin=smooth((h-12)/14)*smooth((101-h)/18)*smooth((ax-24)/13);
            skin+=smooth((-h-29)/15)*smooth((63+h)/13);
            skin*=smooth((channel(lateral,0)-channel(lateral,2)-6)/28.f)*(1-edge);
            const Projection *photo=ob+projection;
            if(skin>0&&a->baseLight&&photo->baseLight){
                float cover=skin*smooth((61-ax)/16)*smooth((y-31)/19);
                if(cover>0)lateral=registeredSkin(central,lateral,gainAt(a->baseLight,SKIN_GRID,u,v),
                    gainAt(photo->baseLight,SKIN_GRID,su,sv),cover,x<0);
            }
            const Projection *grain=m->lateralGrain+projection;
            if(skin>0&&diffuse&&specular&&grain->pixels){
                float w=outer*skin;
                grainBlend*=1-w;
                flankGrain(m,grain,su,sv,x,projection,w*m->grainWeight,&slope,&gloss);
            }
        }
        central=mixColor(central,lateral,(int)(outer*256));
        U32 cheek=m->skin;
        if(edge>0&&side->pixels){
            // The ear is a separate surface. Do not project its helix or
            // the photographed earlobe a second time onto the cheek.
            float uSide=side->u+(y+14)*side->scale;
            U32 temple=bilinear(side,uSide,side->v+(m->eye-z)*side->scale);
            U32 under=mixColor(m->skin,0x311d14,66);
            cheek=mixColor(under,temple,(int)(256*smooth((y+15)*.065f)));
            float tuck=smooth((z-64)*.022f);
            float nape=smooth((-y-23+18*tuck)*.044f)*smooth((z-35)*.022f);
            if(nape>0){
                U32 strand=raw(side,side->u+(y-13)*side->scale,side->v+(m->eye-z)*side->scale);
                float dark=smooth((channel(m->hair,1)+72-channel(strand,1))*.022f);
                U32 base=mixColor(under,mixColor(m->hair,strand,(int)(190*dark)),(int)(130+126*dark));
                cheek=mixColor(cheek,base,(int)(256*nape));
            }
        }
        central=mixColor(central,cheek,(int)(edge*256));
    }
    if(grainBlend>.001f){
        U32 texel=raw(&m->grain,u,v);
        float dx=(channel(texel,0)-128)*.0031f*grainBlend,dz=(channel(texel,1)-128)*.0031f*grainBlend;
        slope+=dx*m->lightX+dz*m->lightZ;
        gloss+=(channel(texel,2)-128)*.009f*grainBlend+7*(dx*m->halfX+dz*m->halfZ);
    }
    if(diffuse&&specular){
        *diffuse+=slope;
        *specular*=clamp(1+gloss,.38f,1.85f);
    }
    const Iris *iris=m->iris+(x>0);
    if(side->pixels&&m->profile<.58f&&ax>8&&z>m->eye-27&&z<m->eye+33){
        // A grazing view still benefits from the calibrated orbital rim.
        float w=smooth((.58f-m->profile)*2.7f)*smooth((ax-8)*.10f)*smooth((y-32)*.053f);
        w*=smooth((z-m->eye+27)*.079f)*smooth((m->eye+33-z)*.093f);
        if(iris->valid)w*=smooth((square(z-m->eye)-46)*.006f);
        float su=side->u+(y+11)*side->scale;
        U32 lash=bilinear(side,su,side->v+(m->eye-z-2)*side->scale);
        central=mixColor(central,lash,(int)(w*256));
    }
    if(m->trace.rows&&m->profile<.64f&&z<m->eye&&z>0&&y>45){
        // Depth-aligned projection for the nostril, lips and chin. Move
        // the sample a texel inside the silhouette to exclude background.
        float row=clamp((m->eye-z)*side->scale,0,m->trace.rows-.001f);
        int j=(int)row;
        const float *curve=m->trace.edge;
        float rim=curve[j]+(curve[j+1]-curve[j])*(row-j);
        float su=curve[0]+(y-80)*m->trace.rows/m->length;
        float dy=m->surface?registrationShift(m->surface,SIDE_REF,row/m->trace.rows):0;
        U32 col=bilinear(side,clamp(su,0,rim-1.15f),side->v+row+dy);
        float w=smooth((.64f-m->profile)*1.9f)*smooth((y-45)*.048f);
        w*=smooth((m->eye-z)*.052f)*smooth(z*.09f)*smooth((48-ax)*.062f);
        central=mixColor(central,col,(int)(w*243));
    }
    if(iris->valid&&y>29&&z>m->eye-20&&z<m->eye+20){
        // Neither side photograph follows the moving iris. Keep its
        // socket, but remove all duplicate lashes across the aperture
        // and extend the guard onto the tendon as the eye closes.
        float dx=x-iris->x,h=z-m->eye;
        float reach=1-m->opening;
        float w=smooth((1.5f+reach*.3f-square(dx/19.f)-square(h/13.f))*1.7f);
        w*=smooth((y-29)*.073f);
        central=mixColor(central,neutral,(int)(256*w));
    }
    if(y>42&&z>m->mouth-22&&z<m->mouth+20&&m->lipMotion>0){
        // Reproject the mobile vermilion from the neutral lip rings.
        // The coarser side capture can contain a closed-mouth seam,
        // stubble or teeth at a different height from the animated jaw.
        float dz=z-m->mouth;
        float w=smooth((m->lipWidth+11-ax)*.082f)*smooth((310-dz*dz)*.0048f);
        w*=m->lipMotion*smooth((y-42)*.056f);
        central=mixColor(central,neutral,(int)(256*w));
    }
    if(y>29&&z>m->eye-17&&z<m->eye+13&&ax>5&&ax<59)
        central=shadeEye(m,central,x,y,z,part);
    if(part==FACE_MAP&&diffuse&&specular)central=dermis(m,central,x,y,z,specular);
    central=tint(m,central);
    // Under the jaw the front camera would project the neck/collar.
    float under=smooth((33-y)*.031f)*smooth((52-z)*.047f);
    return mixColor(central,mixColor(m->skin,0x361d17,55),(int)(215*under));
}
