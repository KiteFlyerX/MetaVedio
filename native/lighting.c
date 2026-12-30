#include "mesh.h"

// Materials are generated once. Noise wraps over each octave so the joins are seamless.
static U8 tiles[EYE][512*512];
static U8 cafeShade[256*256];
static float square(float x){return x*x;}
// One cached footprint per repeated group of fixed furniture. Sample in
// street coordinates so the soft contact remains attached as the camera moves.
static void initTerrace(void){
    Vec chair=cafeChair(1);
    for(int j=0;j<256;j++)for(int i=0;i<256;i++){
        float x=-4.14f+(i+.5f)*2.08f/256;
        float y=(j+.5f)*3.6f/256-1.8f;
        float dx=x-chair.x,dy=(y<0?-y:y)-(chair.y-cafeY(0));
        float base=square(x+2.68f)+y*y;
        float shade=.32f*clamp((-3.39f-x)*1.5f,0,1);
        shade+=.27f/(1+23*(base>.064f?base-.064f:0));
        shade+=.25f/(1+14*(dx*dx+dy*dy));
        float legs=square((dx<0?-dx:dx)-.172f)+square((dy<0?-dy:dy)-.165f);
        shade+=.36f/(1+1150*legs);
        cafeShade[j*256+i]=(U8)(255*clamp(1-shade,.24f,1));
    }
}
static U32 hash2(int x,int y){
    U32 h=(U32)x*0x68bc21ebu+(U32)y*0x02e5be93u;
    h^=h>>15;h*=0x85ebca6bu;h^=h>>13;return h;
}
static float noise(float x,float y,int period){
    x+=4096;y+=4096;
    int i=(int)x,j=(int)y;
    float u=x-i,v=y-j;
    u*=u*(3-2*u);v*=v*(3-2*v);
    int mask=period-1;
    int a=(int)(hash2(i&mask,j&mask)&255),b=(int)(hash2((i+1)&mask,j&mask)&255);
    int c=(int)(hash2(i&mask,(j+1)&mask)&255),d=(int)(hash2((i+1)&mask,(j+1)&mask)&255);
    return ((a+(b-a)*u)*(1-v)+(c+(d-c)*u)*v)/255.f;
}
static U32 pack(float r,float g,float b){
    return ((U32)clamp(r,0,255)<<16)|((U32)clamp(g,0,255)<<8)|(U32)clamp(b,0,255);
}
void initMaterials(void){
    static BOOL ready;
    if(ready)return;
    ready=TRUE;
    initTerrace();
    for(int y=0;y<512;y++)for(int x=0;x<512;x++){
        int i=y*512+x;
        float n=(float)(hash2(x,y)&255)/255-.5f;
        float grain=noise(x/8.f,y/8.f,64)-.5f,cloud=noise(x/64.f,y/64.f,8)-.5f;
        int row=y/32;
        int shift=(int)(hash2(row,7)%64);
        int sx=(x+shift+(int)(3*grain+2*n))&511;
        int tx=sx%64,ty=(y+(int)(2*grain+2*n))&31;
        float stone=199+grain*22+cloud*21+n*22+(float)(hash2(sx/64,row)%32);
        if(tx<2||ty<2)stone*=.62f;
        else if(tx==2||ty==2)stone+=19;
        else if(tx==63||ty==31)stone-=14;
        float fissure=noise(x*.14f+cloud*4,y*.009f,128);
        float strata=noise(x*.28f+3*fissure,y*.055f,128);
        tiles[BARK][i]=(U8)clamp(112+91*fissure+54*strata+29*n+47*grain,42,255);
        float pores=noise(x*.48f,y*.48f,256);
        tiles[PAVER][i]=(U8)clamp(207+cloud*36+grain*24+n*25-(pores<.19f?37:0),90,255);
        tiles[PLASTER][i]=(U8)(220+36*cloud+18*grain+13*n);
        tiles[STONE][i]=(U8)clamp(stone,50,255);
        tiles[TILE][i]=(U8)(193+26*cosine(x*PI/16)+n*22-(y%64<4?45:0));
        tiles[FOLIAGE][i]=(U8)(175+70*grain+56*n+22*cloud);
        tiles[WOOD][i]=(U8)(173+64*noise(x/3.f,y/75.f,128)+18*n);
        tiles[GLASS][i]=(U8)(152+y/6+23*cloud+6*n);
        tiles[LEATHER][i]=(U8)(214+42*cloud+20*n+14*grain);
        tiles[CLOTH][i]=(U8)(222+18*grain+19*n+((x+y)%4<2?5:-5));
        tiles[PORE][i]=(U8)clamp(251+grain*7+cloud*4+n*9-(pores<.15f?9:0),210,255);
        tiles[HAIR_FIBER][i]=(U8)clamp(208+37*grain+17*n+63*(noise(x*.54f,y*.011f,256)-.5f),110,255);
        tiles[RIB][i]=(U8)clamp(215+16*grain+23*n+14*cosine(2*PI*x/8),150,255);
    }
}
U32 materialColor(int material,U32 c,int x,int y){
    U32 k=tiles[material][y*512+x];
    return (c&0xff000000)|((((c&0xff00ff)*k)>>8)&0xff00ff)|((((c&0xff00)*k)>>8)&0xff00);
}

// Keep a pristine street depth and a composite depth. Only rows touched
// by moving objects need restoring before the next view, including seeks.
enum { MAP=2048 };
static float *fixedDepth,*shadowDepth;
typedef struct {int first,past;} ShadowSpan;
static ShadowSpan dirty[MAP];
static Vec center;
static Vec lightPoint(const Surface *s,Vec v){
    Vec d=sub(v,center);
    return vec(MAP*.5f+dot(d,s->sunRight),MAP*.5f+dot(d,s->sunUp),dot(d,s->light));
}
// Shadow-map bias is wider than a sole. Keep the actual heel-to-toe
// frame and apply short-range occlusion only to visible ground pixels.
typedef struct {
    Vec middle,along;
    float radius,span,rise;
} Footprint;
static Footprint soles[OBJECTS*16];
static int soleCount;
void supportShadow(Vec position,Vec along,float radius,float span){
    if(soleCount==COUNT(soles))return;
    soles[soleCount++]=(Footprint){position,along,radius,span,0};
}
void soleContact(Rig *shoe,float width){
    if(soleCount==COUNT(soles))return;
    Vec mid=world(shoe,vec(0,.065f*width,0));
    Vec edge=sub(world(shoe,vec(0,.193f*width,0)),mid);
    float rise=edge.z;edge.z=0;
    float span=root(dot(edge,edge));
    if(span<.001f)return;
    soles[soleCount++]=(Footprint){mid,mul(edge,1/span),.055f*width*shoe->scale.x,span,rise};
}
static void shadeSole(Surface *s,const Footprint *foot,int id,float floor){
    float height=foot->middle.z-floor;
    float halfRise=foot->rise<0?-foot->rise:foot->rise;
    if(height-halfRise>.16f||height+halfRise<-.01f||s->eye.z<=floor)return;
    Vec along=foot->along,side=vec(along.y,-along.x,0);
    Vec base=sub(foot->middle,s->eye);base.z=floor-s->eye.z;
    int x0=s->w,y0=s->h,x1=-1,y1=-1;
    // Tight projected bounds. Off-screen feet cost only four points,
    // even for a portrait filling an entire 1080p frame.
    for(int j=0;j<4;j++){
        Vec q=add(base,mul(side,(j&1?1.f:-1.f)*(foot->radius+.22f)));
        q=add(q,mul(along,(j&2?1.f:-1.f)*(foot->span+.22f)));
        float d=dot(q,s->forward);
        if(d<.075f)return;
        float scale=s->focal/d;
        int x=(int)(s->w*.5f+dot(q,s->right)*scale);
        int y=(int)(s->h*.5f-dot(q,s->up)*scale);
        x0=minI(x0,x-1);x1=maxI(x1,x+1);y0=minI(y0,y-1);y1=maxI(y1,y+1);
    }
    x0=maxI(x0,0);x1=minI(x1,s->w-1);y0=maxI(y0,0);y1=minI(y1,s->h-1);
    if(x0>x1||y0>y1)return;
    float lateral=dot(s->light,side),axial=dot(s->light,along);
    for(int y=y0;y<=y1;y++){
        Vec line=sub(s->skyline,mul(s->up,(float)y));
        for(int x=x0;x<=x1;x++){
            int i=y*s->w+x;
            if(s->ids[i]!=id||s->depth[i]<=0)continue;
            float normal=s->diffuse[i]-s->light.z-.13f;
            if(normal<-.002f||normal>.002f)continue;
            Vec ray=add(line,mul(s->right,(float)x));
            Vec offset=sub(mul(ray,1/(s->depth[i]*s->focal)),base);
            if(offset.z<-.001f||offset.z>.001f)continue;
            float reach=dot(offset,along);
            // Pitch lifts the heel and toe independently. A swinging
            // foot has a wider, fainter penumbra displaced from the key.
            float gap=height+foot->rise*clamp(reach/foot->span,-1,1);
            if(gap>=.16f||gap<-.01f)continue;
            gap=clamp(gap,0,.16f);
            float lift=1-gap/.16f;
            float pitch=.012f+.55f*gap;
            float spread=.053f+.63f*gap;
            float dx=(dot(offset,side)+pitch*lateral)/(foot->radius+spread);
            float dy=(reach+pitch*axial)/(foot->span+spread);
            float a=1-dx*dx-dy*dy;
            if(a<=0)continue;
            float weight=a*a*(3-2*a)*lift*lift;
            s->pixels[i]=mixColor(s->pixels[i],0x161116,(int)(156*weight));
        }
    }
}
void groundContact(Surface *s,const Project *p,int frame){
    if(!soleCount)return;
    for(int i=0;i<p->count;i++){
        const Object *o=p->obj+i;
        // Flat stage platforms have their pivot at the bottom of the slab.
        // shadeSole limits the footprint to pixels owned by this support.
        BOOL platform=o->type==BOX&&o->size.z<=.15f;
        if(o->type!=GROUND&&o->type!=STREET&&!platform)continue;
        float z=atFrame(o,frame).position.z;
        if(platform)z+=o->size.z;
        for(int j=0;j<soleCount;j++){
            shadeSole(s,soles+j,o->id,z);
            if(o->type==STREET)shadeSole(s,soles+j,o->id,z+.093f*o->size.z);
        }
    }
}
void shadowBegin(Surface *s,Vec origin,BOOL changed){
    soleCount=0;
    center=origin;
    Vec side=unit(cross(s->light,vec(0,0,1)));
    s->sunRight=mul(side,56);
    s->sunUp=mul(cross(s->light,side),56);
    if(!shadowDepth){
        shadowDepth=allocate(MAP*MAP*sizeof(float));
        changed=TRUE;
    }
    if(changed){
        for(int i=0;i<MAP*MAP;i++)shadowDepth[i]=-10000;
        if(fixedDepth)for(int i=0;i<MAP*MAP;i++)fixedDepth[i]=-10000;
    }
    for(int y=0;y<MAP;y++){
        if(!changed&&dirty[y].first<dirty[y].past){
            int first=y*MAP+dirty[y].first,end=y*MAP+dirty[y].past;
            if(fixedDepth)for(int i=first;i<end;i++)shadowDepth[i]=fixedDepth[i];
            else for(int i=first;i<end;i++)shadowDepth[i]=-10000;
        }
        dirty[y]=(ShadowSpan){MAP,0};
    }
}
void castShadow(Surface *s,const Mesh *mesh,int fixed){
    // The fixed street is submitted first on rebuilds. A portrait or
    // empty stage never needs a second 2048 x 2048 depth allocation.
    if(fixed&&!fixedDepth){
        fixedDepth=allocate(MAP*MAP*sizeof(float));
        for(int i=0;i<MAP*MAP;i++)fixedDepth[i]=-10000;
    }
    for(int j=0;j<mesh->count;j++){
        const Facet *f=&mesh->faces[j];
        if(f->color&UNLIT)continue;
        Vec a=lightPoint(s,f->a.p),b=lightPoint(s,f->b.p),c=lightPoint(s,f->c.p);
        int x0=maxI(0,minI((int)a.x,minI((int)b.x,(int)c.x)));
        int x1=minI(MAP-1,maxI((int)a.x,maxI((int)b.x,(int)c.x)));
        int y0=maxI(0,minI((int)a.y,minI((int)b.y,(int)c.y)));
        int y1=minI(MAP-1,maxI((int)a.y,maxI((int)b.y,(int)c.y)));
        if(x0>x1||y0>y1)continue;
        Vec d=sub(b,a),e=sub(c,a);
        float det=d.x*e.y-d.y*e.x;
        if(det>-.001f&&det<.001f)continue;
        float dx=e.y/det,dy=-e.x/det,ex=-d.y/det,ey=d.x/det;
        float left=x0+.5f-a.x;
        for(int y=y0;y<=y1;y++){
            float row=y+.5f-a.y;
            float u=left*dx+row*dy,v=left*ex+row*ey;
            for(int x=x0;x<=x1;x++,u+=dx,v+=ex){
                if(u<0||v<0||u+v>1)continue;
                float z=a.z+d.z*u+e.z*v;
                int i=y*MAP+x;
                if(z>shadowDepth[i]){
                    shadowDepth[i]=z;
                    if(fixed)fixedDepth[i]=z;
                    else{
                        dirty[y].first=minI(dirty[y].first,x);
                        dirty[y].past=maxI(dirty[y].past,x+1);
                    }
                }
            }
        }
    }
}
static float lit(Vec p,float bias){
    int x=(int)(p.x-.5f),y=(int)(p.y-.5f);
    if((U32)x>=MAP-1||(U32)y>=MAP-1)return 1;
    float u=p.x-.5f-x,v=p.y-.5f-y,z=p.z+bias;
    int i=x+y*MAP;
    float a=(float)(shadowDepth[i]<z);
    float b=(float)(shadowDepth[i+1]<z);
    i+=MAP;
    float c=(float)(shadowDepth[i]<z);
    float d=(float)(shadowDepth[i+1]<z);
    return (a+(b-a)*u)*(1-v)+(c+(d-c)*u)*v;
}
static float skinTap(int i,float z){
    return clamp(.5f+(z-shadowDepth[i])*21.f,0,1);
}
static float softShadow(Vec p,float bias){
    int x=(int)(p.x-.5f),y=(int)(p.y-.5f);
    if((U32)x>=MAP-1||(U32)y>=MAP-1)return 1;
    float u=p.x-.5f-x,v=p.y-.5f-y,z=p.z+bias;
    int i=x+y*MAP;
    float a=skinTap(i,z),b=skinTap(i+1,z),c=skinTap(i+MAP,z),d=skinTap(i+MAP+1,z);
    return (a+(b-a)*u)*(1-v)+(c+(d-c)*u)*v;
}
static U32 skyColor(Surface *s,Vec ray){
    Vec v=unit(ray);
    float altitude=clamp(v.z,0,1);
    float h=altitude/(altitude+.23f);
    float angle=clamp(dot(v,s->light),0,1);
    float bloom=1/(1+100*(1-angle));
    U32 sky=mixColor(s->haze,s->night?0x070f27:0x286aa2,(int)(320*h));
    if(v.z>0){
        float u=7*v.x/(v.z+.1f),t=7*v.y/(v.z+.1f);
        float clouds=.58f*noise(u,t,256)+.29f*noise(2*u,2*t,256)+.13f*noise(6*u,6*t,256);
        sky=mixColor(sky,s->night?0x5e6780:0xfff5e1,(int)((clouds-.49f)*510));
        sky=mixColor(sky,s->night?0xdbe3ff:0xffefbb,(int)(bloom*160));
        if(angle>.99991f)return s->night?0xe3ebff:0xfffbdc;
    }
    if(s->street){
        float broad=noise(v.x*4,v.y*4,64),peaks=noise(v.x*18,v.y*18,128);
        float ridge=.036f+broad*.156f+peaks*.04f+noise(v.x*73,v.y*73,256)*.014f+
            noise(v.x*221,v.y*221,256)*.005f;
        float dist=ridge-v.z;
        if(dist>0){
            // Slanted ridges and valleys lose contrast towards the shoreline.
            float strata=noise((v.x+v.z*.5f)*58,v.y*58+v.z*10,256)*.46f+
                noise((v.x+v.z*.85f)*180,(v.y-v.z)*180,512)*.25f+
                noise(v.x*365,(v.y+v.z)*277,512)*.29f;
            int ridgeLight=(int)(strata*72+dist*355);
            sky=mixColor(s->night?0x1a2844:0x718497,s->haze,ridgeLight);
            float low=.008f+.071f*noise(v.x*9+17,v.y*9,256)+.008f*noise(v.x*189,v.y*189,256);
            if(v.z<low){
                float forest=noise(v.x*471,v.z*105,128);
                sky=mixColor(s->night?0x111e35:0x355657,s->haze,(int)(15+strata*39+forest*22+(low-v.z)*670));
            }
        }
    }
    return sky;
}
void drawSky(Surface *s){
    // Backdrop is evaluated after rasterization, only where depth is still empty.
    s->skyline=sub(sub(mul(s->forward,s->focal),mul(s->right,.5f*(s->w-1))),mul(s->up,-.5f*(s->h-1)));
}
static float contact(const Surface *s,int i,float z){
    int stride=s->w;
    float d=s->depth[i];
    int radius=limit((int)(s->focal*.045f*d),1,10);
    int row=stride*radius;
    int neighbors[4]={i-radius,i+radius,i-row,i+row};
    float occlusion=0;
    for(int k=0;k<4;k++){
        float dz=(s->depth[neighbors[k]]-d)*z*z;
        if(dz>.024f&&dz<.75f)occlusion+=.075f*(1-dz);
    }
    return 1-occlusion;
}
static Vec localPoint(Surface *s,Vec w){
    Vec d=sub(w,s->quayOrigin);
    return vec(dot(d,s->quayX)/s->quayScale.x,dot(d,s->quayY)/s->quayScale.y,d.z/s->quayScale.z);
}
static U32 waterColor(Surface *s,Vec pos,Vec ray,float z){
    Vec p=localPoint(s,pos);
    float swell=noise(p.x*.85f+s->time*.3f,p.y*3,512);
    float ripple=noise(p.x*2+swell,p.y*12-s->time,256);
    float small=noise(p.x*6-s->time*.74f,p.y*31+ripple,256);
    float wave=.31f*swell+.45f*ripple+.24f*small;
    float glint=clamp((wave-.71f)*6,0,1);
    float facing=clamp(-unit(ray).z,0,1);
    U32 deep=s->night?0x0f293a:0x195263;
    U32 surface=mixColor(deep,s->night?0x537799:0xaac6c2,(int)(wave*205-140*facing));
    Vec reflection=ray;
    reflection.z=-ray.z+(wave-.5f)*s->focal*.4f;
    surface=mixColor(surface,skyColor(s,reflection),(int)(125-115*facing+35*(wave-.5f)));
    int glimmer=(int)(glint*glint*(s->night?89:207));
    surface=mixColor(surface,0xfff0ca,glimmer);
    return mixColor(surface,s->haze,(int)(z*150/(z+145)));
}
// Shade recessed shop geometry through a virtual pane at the shopfront.
// Use the view ray for the reflected waterfront. Merchandise remains actual
// depth-tested geometry and moves in parallax behind the window frames.
static U32 displayGlass(Surface *s,U32 color,Vec pos,Vec ray,float z,float ao){
    Vec p=localPoint(s,pos);
    float y=p.y+11.3f;
    y-=6.6f*(int)(y/6.6f+.5f);
    y-=2.12f*(int)(y/2.12f+(y<0?-.5f:.5f));
    float dx=(p.x+4.65f)*.61f,dy=(y<0?-y:y)-.404f,dz=p.z-1.61f;
    float lamp=1/(1+17*(dx*dx+dy*dy+dz*dz));
    float glow=clamp(.66f-dz*2,.1f,1);
    float light=(s->night?.29f:.37f)+lamp*glow*1.72f;
    U32 room=pack(((color>>16)&255)*light*ao+lamp*94,
                  ((color>>8)&255)*light*ao*.85f+lamp*52,
                  (color&255)*light*ao*.71f+lamp*21);
    if(color&UNLIT)room=0xffe4a3;
    Vec view=unit(ray);
    float facing=-dot(view,s->quayX);
    if(facing>.02f&&p.x<-4.035f){
        float path=((-4.035f-p.x)*s->quayScale.x)/facing;
        float pane=p.y-path*dot(view,s->quayY)/s->quayScale.y;
        float h=p.z-path*view.z/s->quayScale.z;
        float u=pane+6.8f*dot(view,s->quayY)/facing;
        float v=h+6.8f*view.z/facing;
        // A low-frequency quay, ridge line, and broken tree canopy.
        float slope=noise(u*.46f,9,256);
        U32 reflected=mixColor(0x54706c,0xacc5cc,(int)(clamp(v-1.5f-slope,0,1)*256));
        if(v<.7f)reflected=mixColor(0xc4ae91,0x577879,(int)((v+.16f)*350));
        float tree=u+2.26f;
        tree-=8.05f*(int)(tree/8.05f+(tree<0?-.5f:.5f));
        tree+=.041f*v;
        if(tree*tree<.025f)reflected=0x273c39;
        else if(v>1.9f&&tree*tree<4.8f){
            float cover=noise(u*6,v*6,256)*.52f+noise(u*21,v*24,256)*.48f;
            reflected=mixColor(reflected,0x33473d,(int)((cover-.33f)*782));
        }
        float grazing=1-facing;
        int amount=(int)((s->night?18:59)+grazing*grazing*112);
        room=mixColor(room,reflected,amount);
    }
    return mixColor(room,s->haze,(int)(256*z/(z+(s->fog?24.f:86.f))));
}
// Integrate incident light, never neighbouring pigment or specular. The
// diffuse buffer holds the signed cosine, so rectify before averaging.
// The shadow map is coarser (18 mm per texel) than all scattering lobes.
static float skinFlux(float n){
    float t=clamp(n+.32f,0,1.32f);
    return t<.54f?t*t*(.5f/.54f):t-.27f;
}
// Diffuse light enters the skin *after* visibility. Store only irradiance
// and two surface visibility terms, never the actor's RGB. Normalisation
// leaves headroom for the wrapped cosine at normal incidence.
typedef struct { WORD flux; U8 lit,shade; } SkinLight;
static SkinLight incident(float cosine,float visibility,float shade){
    float e=skinFlux(cosine)*(.24f+.76f*visibility)*(1-.78f*shade);
    return (SkinLight){(WORD)(60000*clamp(e,0,1.09f)+.5f),
        (U8)(255*visibility+.5f),(U8)(255*shade+.5f)};
}
static BOOL scattering(const Surface *s,int i){
    return (s->pixels[i]&(PERSON|SKIN))==(PERSON|SKIN)&&s->bounce[i]<=PHOTO_SKIN;
}
static float scatterRing(const Surface *s,const SkinLight *map,int i,float z,int a,int b,int radius,float reach){
    int ax=radius*a,ay=radius*b;
    int step[4]={ax,-ax,ay,-ay};
    float gain=0,weight=0;
    float inv=s->depth[i],scale=z*z/reach;
    for(int k=0;k<4;k++){
        int j=i+step[k];
        if(!s->depth[j]||s->ids[j]!=s->ids[i]||!scattering(s,j))continue;
        float dz=(s->depth[j]-inv)*scale;
        float t=clamp(1-dz*dz,0,1);
        // Endpoints alone can bridge a mouth gap or a silhouette. Check
        // the skin halfway along long taps. Subtract the interpolated
        // inverse depth so an oblique plane is still a valid path.
        if(radius>1&&t>0){
            int h=radius/2;
            int mid=i+((k&1)?-h:h)*(k<2?a:b);
            if(s->ids[mid]!=s->ids[i]||!scattering(s,mid)||!s->depth[mid])continue;
            float deviation=(s->depth[mid]-inv)*scale-dz*((float)h/radius);
            t*=clamp(1-4*deviation*deviation,0,1);
        }
        weight+=t*t;
        gain+=t*t*((int)map[j].flux-(int)map[i].flux);
    }
    return gain/(60000*(1+weight));
}
// Interpolate the two adjacent footprints around every half-pixel
// threshold. This keeps the same millimetre-scale lobe during a dolly
// without changing the z or pigment buffers. Never read past the guard.
static float profileRing(const Surface *s,const SkinLight *map,int i,float z,float radius,
                         int start,int stop,int diagonal,float depth){
    float r=clamp(radius,(float)start,(float)stop);
    int k=(int)r;
    float t=clamp((r-k-.24f)/.52f,0,1);
    int a=diagonal?s->w-1:1,b=diagonal?s->w+1:s->w;
    if(t>=1)return scatterRing(s,map,i,z,a,b,k+1,depth);
    float lo=scatterRing(s,map,i,z,a,b,k,depth);
    if(t==0)return lo;
    float hi=scatterRing(s,map,i,z,a,b,k+1,depth);
    return lo+t*t*(3-2*t)*(hi-lo);
}
// Three diffusion profiles. The middle ring is staggered. Preserve the
// surface reflection, local pigment and a narrow epidermal contribution.
static Vec skinTransport(const Surface *s,const SkinLight *map,int i,float z,float density){
    float flux=map[i].flux/60000.f;
    if(density<=.33f)return vec(flux,flux,flux);
    float a=profileRing(s,map,i,z,density*.64f,1,5,0,.0025f);
    float b=profileRing(s,map,i,z,density*1.23f,1,7,1,.0048f);
    float c=profileRing(s,map,i,z,density*3.7f,2,10,0,.008f);
    float t=clamp((density-.33f)*1.7f,0,1);
    return vec(flux+t*(.24f*a+.31f*b+.33f*c),
               flux+t*(.4f*a+.22f*b+.09f*c),
               flux+t*(.42f*a+.13f*b+.02f*c));
}
// The street shadow map cannot resolve an eyelid, nose or lip. Probe
// the actual camera depth near the ray to the key. Only this actor can
// add a local shadow. A different subject belongs to the scene map.
static float blocker(const Surface *s,int j,int id,float rayZ,float bias){
    float dz=(rayZ*s->depth[j]-1)*rayZ;
    if(dz<=bias||dz>=.045f||s->ids[j]!=id)return 0;
    return clamp((dz-bias)*360,0,1)*clamp((.045f-dz)*55,0,1);
}
static float reliefShadow(const Surface *s,int x,int y,float z,float density,Vec key){
    if(density<=.48f||key.z>=.12f)return 0;
    float weight=clamp((density-.48f)*1.4f,0,1)*clamp((.12f-key.z)*4,0,1);
    if(weight<=0)return 0;
    float dx=key.x*s->focal-(x+.5f-s->w*.5f)*key.z;
    float dy=key.y*s->focal-(y+.5f-s->h*.5f)*key.z;
    int id=s->ids[y*s->w+x];
    float shade=0;
    for(int k=0;k<3;k++){
        float distance=.0035f*(1<<k);
        float rayZ=z+key.z*distance;
        if(rayZ<=.01f)break;
        float step=distance/rayZ;
        float u=x+dx*step,v=y+dy*step;
        if(u<0||u>=s->w-1||v<0||v>=s->h-1)break;
        int a=(int)u,b=(int)v,j=b*s->w+a;
        u-=a;v-=b;
        float bias=.0008f+.10f*distance;
        float tl=blocker(s,j,id,rayZ,bias),tr=blocker(s,j+1,id,rayZ,bias);
        float bl=blocker(s,j+s->w,id,rayZ,bias),br=blocker(s,j+s->w+1,id,rayZ,bias);
        float w=(tl+(tr-tl)*u)*(1-v)+(bl+(br-bl)*u)*v;
        // Longer rays are increasingly incomplete in camera space.
        // Hand the broad shadow back to the world map progressively.
        w*=1-.29f*k;
        if(w>shade)shade=w;
    }
    return shade*weight;
}
// Thin pinna cartilage transmits more long wavelengths than the bowl.
// Keep this independent of the oil film, including under a grazing key.
static float transmitted(float tag,float diffuse,float visibility){
    return tag<=PHOTO_EAR?(PHOTO_EAR-tag)*clamp((-diffuse-.06f)*1.6f,0,1)*visibility:0;
}
BOOL skinTransportTest(void){
    enum { N=25, C=N*N/2 };
    static U32 color[N*N];
    SkinLight map[N*N];
    static int id[N*N];
    static float depth[N*N],bounce[N*N],light[N*N];
    Surface s={0};
    s.w=s.h=N;s.pixels=color;s.depth=depth;s.ids=id;s.bounce=bounce;s.diffuse=light;
    for(int j=0;j<N*N;j++){
        color[j]=PERSON|SKIN;depth[j]=1;id[j]=7;bounce[j]=PHOTO_SKIN;light[j]=0;
        map[j]=incident(0,1,0);
    }
    float zero=map[C].flux/60000.f;
    Vec flat=skinTransport(&s,map,C,1,1);
    if(flat.x!=zero||flat.y!=zero||flat.z!=zero)return FALSE;
    map[C+4]=incident(1,1,0);
    Vec edge=skinTransport(&s,map,C,1,1);
    if(!(edge.x>edge.y&&edge.y>edge.z&&edge.z>zero))return FALSE;
    bounce[C+2]=PHOTO_FILL;
    if(skinTransport(&s,map,C,1,1).x!=zero)return FALSE;
    bounce[C+2]=PHOTO_SKIN;
    depth[C+2]=1.009f;
    if(skinTransport(&s,map,C,1,1).x!=zero)return FALSE;
    depth[C+2]=1.002f;depth[C+4]=1.004f;
    if(skinTransport(&s,map,C,1,1).x<=zero)return FALSE;
    depth[C+2]=1;
    // Disconnected surfaces, another performer, hair and cornea must
    // contribute no light even where their projections touch.
    depth[C+4]=.95f;
    map[C-4]=map[C+1]=map[C-N]=map[C+4];
    id[C-4]=3;bounce[C+1]=PHOTO_FILL;color[C-N]=PERSON;
    edge=skinTransport(&s,map,C,1,1);
    if(edge.x!=zero||edge.y!=zero||edge.z!=zero)return FALSE;
    // A camera crossing the old radius rounding plane must stay smooth.
    depth[C+4]=1;bounce[C+1]=PHOTO_SKIN;map[C+1]=incident(0,1,0);
    float d=3.5f/3.7f;
    Vec lo=skinTransport(&s,map,C,1,d-.0001f),hi=skinTransport(&s,map,C,1,d+.0001f);
    if(!(hi.x>lo.x&&hi.x-lo.x<.0002f&&lo.x>zero))return FALSE;
    s.focal=1000;
    Vec key=vec(.8f,0,-.6f);
    if(reliefShadow(&s,N/2,N/2,1,1,key)!=0)return FALSE;
    depth[C+3]=1.013f;
    float occlusion=reliefShadow(&s,N/2,N/2,1,1,key);
    if(occlusion<.5f||reliefShadow(&s,N/2,N/2,1,1,vec(-.8f,0,-.6f))!=0)return FALSE;
    id[C+3]=5;
    if(reliefShadow(&s,N/2,N/2,1,1,key)!=0)return FALSE;
    if(transmitted(PHOTO_EAR-1,-1,1)!=1||transmitted(PHOTO_SKIN-1,-1,1)||
       transmitted(PHOTO_EAR-1,1,1)||transmitted(PHOTO_EAR-1,-1,0))return FALSE;
    // A small contact shadow admits red light from adjacent tissue.
    // A uniformly occluded patch must stay dark, even on bright pigment.
    for(int j=0;j<N*N;j++)map[j]=incident(.8f,1,1);
    float dark=map[C].flux/60000.f;
    Vec shadow=skinTransport(&s,map,C,1,1);
    if(shadow.x!=dark||shadow.y!=dark||shadow.z!=dark)return FALSE;
    map[C+4]=incident(.8f,1,0);
    Vec rim=skinTransport(&s,map,C,1,1);
    if(!(rim.x>rim.y&&rim.y>rim.z&&rim.z>dark&&rim.x<skinFlux(.8f)))return FALSE;
    color[C+4]|=0xffffff;
    if(skinTransport(&s,map,C,1,1).x!=rim.x)return FALSE;
    WCHAR line[112];
    wsprintfW(line,L"Skin transport: radius crossing %u ppm, local occlusion %u permille\r\n",
        (U32)((hi.x-lo.x)*1.e6f),(U32)(occlusion*1000));
    logLine(line);
    wsprintfW(line,L"Dermal shadow: uniform %d, edge RGB %d/%d/%d permille\r\n",
        (int)(dark*1000),(int)(rim.x*1000),(int)(rim.y*1000),(int)(rim.z*1000));
    logLine(line);
    return TRUE;
}
static U32 finishPixel(Surface *s,int i,Vec ray,int xPixel,int yPixel,const SkinLight *map){
    BOOL interior=xPixel>=10&&xPixel<s->w-10&&yPixel>=10&&yPixel<s->h-10;
    float iz=s->depth[i];
    if(!iz){
        if(s->study){
            float d=dot(ray,s->forward);
            float radius=dot(ray,ray)/(d*d)-1;
            return mixColor(0x263944,0x10181f,(int)(256*clamp(radius*5,0,1)));
        }
        return skyColor(s,ray);
    }
    U32 color=s->pixels[i];
    float z=1/iz;
    float diffuse=s->diffuse[i];
    Vec worldPos=add(s->eye,mul(ray,z/s->focal));
    if(color&WATER)return waterColor(s,worldPos,ray,z);
    float ao=interior?contact(s,i,z):1;
    if(color&INTERIOR)return displayGlass(s,color,worldPos,ray,z,ao);
    if(color&TERRACE){
        Vec p=localPoint(s,worldPos);
        float repeat=(p.y-cafeY(0))/3.6f+.5f;
        if(repeat>=0&&repeat<CAFE_TABLES){
            int x=limit((int)((p.x+4.14f)*(256/2.08f)),0,255);
            int y=(int)(repeat*256)&255;
            ao*=cafeShade[y*256+x]*(1.f/255.f);
        }
    }
    float nl=clamp(diffuse,0,1);
    BOOL flesh=(color&PERSON)&&s->bounce[i]<=PHOTO_SKIN;
    BOOL prepared=map&&flesh&&(color&SKIN);
    float visibility;
    if(prepared)visibility=map[i].lit/255.f;
    else{
        Vec sunPos=lightPoint(s,worldPos);
        float bias=.023f+.064f*(1-nl);
        visibility=flesh?softShadow(sunPos,bias):lit(sunPos,bias);
    }
    if(s->clay&&(color&PERSON)){
        float value=(112+78*diffuse+38*nl*visibility)*(.75f+.25f*ao);
        return pack(value*1.025f,value,value*.962f);
    }
    float sun=nl*visibility;
    float glancing=clamp(.5f+diffuse*.45f,0,1);
    float base=.46f+.22f*glancing;
    if(color&LEAF)base+=.115f;
    BOOL hair=(color&PERSON)&&hairSample(s->bounce[i]);
    BOOL oral=(color&PERSON)&&oralSample(s->bounce[i]);
    BOOL photo=flesh||hair;
    float redScatter=0,blueScatter=0,reflection=0,through=0;
    if(color&PERSON){
        if(photo){
            // Relight the calibrated residual diffuse colour and compute
            // gloss separately so it does not follow subsurface transport.
            ao=.80f+.20f*ao;
            base=.89f+.048f*glancing;
            sun=.17f*nl*visibility;
            if(flesh&&(color&SKIN)){
                float density=s->focal*iz*.001f; // pixels per millimetre
                float shade=map?map[i].shade/255.f:0;
                float flux=map?map[i].flux/60000.f:skinFlux(diffuse)*(.24f+.76f*visibility);
                Vec scatter=interior&&map?skinTransport(s,map,i,z,density):vec(flux,flux,flux);
                float tag=s->bounce[i];
                through=transmitted(tag,diffuse,visibility);
                if(tag>PHOTO_EAR)reflection=(PHOTO_SKIN-tag)*visibility*(1-shade);
                float key=.373f;
                base=.770f+.060f*glancing-.035f*shade;
                sun=key*scatter.y;
                redScatter=key*(scatter.x-scatter.y);
                blueScatter=key*(scatter.z-scatter.y);
            }else if(flesh){
                base=.83f+.05f*glancing;
                sun=.245f*skinFlux(diffuse)*(.32f+.68f*visibility);
            }
        }else if(oral){
            base=s->bounce[i]-ORAL_FILL;
            ao=.71f+.29f*ao;
        }else base+=s->bounce[i]+.07f;
        if((color&SKIN)&&!photo){
            base+=.079f;
            // Soften contact and shadow transitions across small facial features.
            ao=.65f+.35f*ao;
            sun=.35f*nl*(.38f+.62f*visibility);
        }
    }
    float r=(float)((color>>16)&255),g=(float)((color>>8)&255),b=(float)(color&255);
    float warm=0;
    if(s->night&&s->street){
        Vec q=localPoint(s,worldPos);
        float dx=q.x-2.98f;
        float dy=q.y-2.6f;
        dy-=8*(float)(int)(dy/8+(dy>=0?.5f:-.5f));
        float dz=q.z-2.65f;
        float shop=q.x+4.1f;
        warm=4.1f/(1.6f+dx*dx+dy*dy+dz*dz)+1.6f/(1.8f+shop*shop+dz*dz);
        if(color&PERSON)warm*=clamp(base,.18f,1.15f);
    }
    if(color&UNLIT)return color&0xffffff;
    {
        if(s->night){
            r=r*(.21f*base+.17f*(sun+redScatter)+warm)*ao+4;
            g=g*(.32f*base+.23f*sun+.59f*warm)*ao+9;
            b=b*(.55f*base+.41f*(sun+blueScatter)+.24f*warm)*ao+16;
            // A cool key should still catch moving lips and oily skin.
            float gleam=reflection*13.f/(1+.36f*reflection);
            r+=.62f*gleam+through*6;g+=.78f*gleam+through;b+=gleam;
        }else if(oral){
            float indirect=clamp(.64f-base,0,1);
            r=r*(base+.19f*indirect+.84f*sun)*ao+5;
            g=g*(base-.055f*indirect+.79f*sun)*ao+2;
            b=b*(.97f*base+.72f*sun)*ao+4;
        }else if(photo){
            r=r*(base+(sun+redScatter)*1.045f)*ao;
            g=g*(base+sun)*ao;
            b=b*(base+(sun+blueScatter)*.945f)*ao;
            if(flesh&&(color&SKIN)){
                float warmEdge=clamp(1-diffuse*diffuse*2,0,1)*(.37f+.63f*visibility);
                float highlight=reflection*29.f/(1+.36f*reflection);
                r+=4.1f*warmEdge+highlight+through*23;
                g+=1.54f*warmEdge+highlight*.99f+through*4;
                b+=highlight*.96f+through;
                // Roll off the bright end smoothly, retaining local contrast.
                float excess=clamp(r-218,0,120);
                r-=excess*excess/(excess+61);
            }
        }else{
            r=r*(base*.86f+.95f*sun)*ao+6;
            g=g*(base*.98f+.81f*sun)*ao+10;
            b=b*(base*1.14f+.57f*sun)*ao+15;
        }
        if(hair){
            // Neutral glints from the cuticle and warmer transmitted light
            // on fibres seen against the key. Preserve the portrait's dye.
            float rim=clamp(.38f-.8f*diffuse,0,1);
            float highlight=(s->bounce[i]-PHOTO_FILL)*(.32f+.68f*visibility)*ao;
            float sheen=highlight*(s->night?20.f:48.f);
            // A grazing normal alone is not enough to warm a reflection.
            // Require a key behind the shaft and retain the photographed
            // red / blue balance when estimating transmitted colour.
            float back=rim*clamp((dot(unit(ray),s->light)+.12f)*1.35f,0,1);
            float amber=back*clamp(.18f+(r-b)/(r+b+20),0,.64f);
            r+=sheen*(s->night?.66f+.25f*amber:1.f+amber);
            g+=sheen*(.95f+.07f*back);
            b+=sheen*(s->night?1.18f-.54f*amber:.94f-.68f*amber);
        }
        if(color&METAL){
            float shine=nl*nl;shine=shine*shine;shine*=shine;
            float amount=shine*visibility*75;
            r+=amount;g+=amount;b+=amount;
        }
        if((color&SKIN)&&!photo){r*=s->night?.98f:1.101f;g*=.992f;b*=.837f;}
        color=pack(r,g,b);
    }
    int depth=(int)(256*z/(z+(s->fog?24.f:86.f)));
    color=mixColor(color,s->haze,depth);
    if(hair){
        float sky=hairSky(s->bounce[i]);
        if(sky>0)color=mixColor(color,skyColor(s,ray),(int)(sky*256));
    }
    return color;
}
static void lampBloom(Surface *s,U32 *pixels){
    for(int j=0;j<8;j++){
        Vec origin=add(s->quayOrigin,mul(s->quayX,2.98f*s->quayScale.x));
        origin=add(origin,mul(s->quayY,(-5.4f+j*8)*s->quayScale.y));
        origin.z+=2.65f*s->quayScale.z;
        Vec offset=sub(origin,s->eye);
        float depth=dot(offset,s->forward);
        if(depth<.32f)continue;
        float k=s->focal/depth;
        int x0=(int)(s->w*.5f+dot(offset,s->right)*k);
        int y0=(int)(s->h*.5f-dot(offset,s->up)*k);
        int radius=limit((int)(k*1.4f),6,s->h);
        float scale=1.f/(radius*radius);
        for(int y=maxI(0,y0-radius);y<minI(s->h,y0+radius);y++){
            for(int x=maxI(0,x0-radius);x<minI(s->w,x0+radius);x++){
                int index=y*s->w+x;
                if(s->depth[index]*(depth-.36f)>1)continue;
                float d=scale*((x-x0)*(x-x0)+(y-y0)*(y-y0));
                if(d>1)continue;
                float amount=110*(1-d)/(1+21*d);
                U32 c=pixels[index];
                pixels[index]=pack((float)(c>>16)+amount,(float)((c>>8)&255)+amount*.61f,(float)(c&255)+amount*.25f);
            }
        }
    }
}
static int contrast(U32 a,U32 b){
    int v=(int)((a>>8)&255)-(int)((b>>8)&255);
    return v<0?-v:v;
}
// Workers only read neighboring pixels from the preceding, completed pass.
typedef struct {
    Surface *surface;
    U32 *resolved;
    volatile LONG nextRow;
    int pass;
    Vec cameraKey;
    SkinLight *map;
} RowJob;
static void renderRows(RowJob *job,int from,int to){
    Surface *s=job->surface;
    U32 *resolved=job->resolved;
    int w=s->w,h=s->h;
    if(job->pass<0){
        for(int y=from;y<to;y++){
            Vec base=sub(s->skyline,mul(s->up,(float)y));
            for(int x=0;x<w;x++){
                int i=y*w+x;
                if(!s->depth[i]||!scattering(s,i))continue;
                float z=1/s->depth[i],n=s->diffuse[i];
                Vec ray=add(base,mul(s->right,(float)x));
                Vec point=add(s->eye,mul(ray,z/s->focal));
                float visible=softShadow(lightPoint(s,point),.023f+.064f*(1-clamp(n,0,1)));
                float density=s->focal*s->depth[i]*.001f;
                float shade=n>-.24f?reliefShadow(s,x,y,z,density,job->cameraKey):0;
                job->map[i]=incident(n,visible,shade*clamp((n+.24f)*4,0,1));
            }
        }
        return;
    }
    if(!job->pass){
        for(int y=from;y<to;y++){
            Vec base=sub(s->skyline,mul(s->up,(float)y));
            for(int x=0;x<w;x++){
                int i=y*w+x;
                resolved[i]=finishPixel(s,i,add(base,mul(s->right,(float)x)),x,y,job->map);
            }
        }
        return;
    }
    // Directional edge filter on high-contrast silhouettes.
    for(int y=from;y<to;y++)for(int x=0;x<w;x++){
        int i=y*w+x;
        U32 c=resolved[i];
        if(x&&y&&x<w-1&&y<h-1){
            int dx=contrast(resolved[i-1],resolved[i+1]),dy=contrast(resolved[i-w],resolved[i+w]);
            if(dx+dy>64){
                int k=dx>dy?w:1;
                c=mixColor(c,mixColor(resolved[i-k],resolved[i+k],128),108);
            }
            // Thin fibres can cover less than a pixel. Blend their
            // silhouettes with a small tent filter, including isolated
            // samples missed by a central difference. Leave skin pores alone.
            if(s->depth[i]&&oralSample(s->bounce[i])){
                // Integrate the very narrow gaps between teeth and the
                // lip margin, without softening the surrounding skin.
                U32 lr=mixColor(resolved[i-1],resolved[i+1],128);
                U32 ud=mixColor(resolved[i-w],resolved[i+w],128);
                c=mixColor(c,mixColor(lr,ud,128),144);
            }else if((s->depth[i]&&hairSample(s->bounce[i]))||
               (dx+dy>72&&((s->depth[i-1]&&hairSample(s->bounce[i-1]))||
                (s->depth[i+1]&&hairSample(s->bounce[i+1]))||
                (s->depth[i-w]&&hairSample(s->bounce[i-w]))||
                (s->depth[i+w]&&hairSample(s->bounce[i+w]))))){
                U32 lr=mixColor(resolved[i-1],resolved[i+1],128);
                U32 ud=mixColor(resolved[i-w],resolved[i+w],128);
                U32 around=mixColor(lr,ud,128);
                int diff=contrast(resolved[i],around);
                if(diff>10)c=mixColor(c,around,minI(168,48+diff));
            }
        }
        s->pixels[i]=c;
    }
}
static void CALLBACK drawRows(PTP_CALLBACK_INSTANCE instance,PVOID context,PTP_WORK work){
    (void)instance;(void)work;
    RowJob *job=context;
    int h=job->surface->h;
    for(;;){
        int y=InterlockedExchangeAdd(&job->nextRow,8);
        if(y>=h)break;
        renderRows(job,y,minI(y+8,h));
    }
}
void develop(Surface *s){
    static U32 *resolved;
    static int workers,capacity;
    int area=s->w*s->h;
    if(!resolved){
        SYSTEM_INFO info;
        GetSystemInfo(&info);
        workers=limit((int)info.dwNumberOfProcessors,1,4);
    }
    // The preceding view joined all passes before releasing its job.
    // Only grow the buffer at a new high-water mark for this process.
    if(area>capacity){
        release(resolved);
        resolved=allocate(area*sizeof *resolved);
        capacity=area;
    }
    RowJob job={s,resolved};
    static SkinLight *map;
    static int lightCapacity;
    if(s->skinDetail&&!s->clay){
        if(area>lightCapacity){
            release(map);
            map=allocate(area*sizeof *map);
            lightCapacity=area;
        }
        job.map=map;
    }
    job.cameraKey=vec(dot(s->light,s->right),-dot(s->light,s->up),dot(s->light,s->forward));
    PTP_WORK work=NULL;
    if(workers>1&&area>=480*270)work=CreateThreadpoolWork(drawRows,&job,NULL);
    for(int pass=job.map?-1:0;pass<2;pass++){
        job.pass=pass;
        job.nextRow=0;
        if(work)for(int i=1;i<workers;i++)SubmitThreadpoolWork(work);
        drawRows(NULL,&job,NULL);
        if(work)WaitForThreadpoolWorkCallbacks(work,FALSE);
        if(!pass&&s->night&&s->street)lampBloom(s,resolved);
    }
    if(work)CloseThreadpoolWork(work);
}
