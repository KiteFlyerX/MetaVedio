#include "mesh.h"

void initSurface(Surface *s){
    initMaterials();
    SIZE_T bytes=MAX_W*MAX_H*4;
    s->pixels=allocate(bytes);s->depth=allocate(bytes);s->ids=allocate(bytes);s->diffuse=allocate(bytes);s->bounce=allocate(bytes);
}
void startFrame(Surface *s,int w,int h,View cam,int night,int fog){
    s->study=FALSE;s->skinDetail=FALSE;
    s->w=w;s->h=h;s->triangles=0;s->missing=cam.missing;
    s->eye=cam.eye;
    s->forward=unit(sub(cam.aim,cam.eye));
    Vec r=cross(s->forward,vec(0,0,1));
    s->right=dot(r,r)<1e-8f?vec(1,0,0):unit(r);
    s->up=cross(s->right,s->forward);
    float half=cam.fov*DEG*.5f;
    s->focal=(float)h*.5f*cosine(half)/sine(half);
    s->light=unit(night?vec(.48f,.9f,.66f):vec(.81f,.72f,.53f));
    s->night=night;s->fog=fog;
    s->haze=night?0x55647c:0xffe4c5;
    for(int i=0;i<w*h;i++){s->depth[i]=0;s->ids[i]=0;}
}
static Vertex transform(const Surface *s,Vertex v){
    Vec d=sub(v.p,s->eye);
    v.p=vec(dot(d,s->right),dot(d,s->up),dot(d,s->forward));
    return v;
}
static Vertex nearHit(Vertex a,Vertex b){
    float t=(.075f-a.p.z)/(b.p.z-a.p.z);
    Vertex c={mixV(a.p,b.p,t),a.u+t*(b.u-a.u),a.v+t*(b.v-a.v),a.light+t*(b.light-a.light),a.bounce+t*(b.bounce-a.bounce)};
    c.sheen=a.sheen+t*(b.sheen-a.sheen);
    c.p.z=.075f;return c;
}
static Vertex project(const Surface *s,Vertex a){
    float z=1/a.p.z;
    a.p=vec((float)s->w*.5f+s->focal*a.p.x*z,(float)s->h*.5f-s->focal*a.p.y*z,z);
    a.u*=z;a.v*=z;a.light*=z;a.bounce*=z;a.sheen*=z;
    return a;
}
static U32 eyeColor(float x,float y){
    float d=x*x+y*y;
    if(d>.00595f*.00595f){
        float shade=clamp((root(d)-.006f)*77,0,1);
        return mixColor(0xc1b7af,0x9e6655,(int)(200*shade))|SKIN;
    }
    float dx=x-.0015f,dy=y-.0017f;
    if(dx*dx+dy*dy<.00079f*.00079f)return 0xece0d4|UNLIT;
    if(d<.0027f*.0027f)return 0x160f12;
    float radial=root(d);
    if(radial>.00552f)return 0x241f20;
    float striae=sine(31*x/radial+9*y/radial);
    return mixColor(0x231920,0x805137,(int)(101-16400*y+22*striae));
}
// Barycentrics in screen space. Interpolate 1/z and UV/z before sampling.
// Intersect the projected triangle with a one-pixel segment across the
// shaft. Use its actual covered length and sample at the interval centre.
// This also resolves fragments that never hit a pixel centre.
static inline BOOL clipFibre(float a,float reciprocal,float *lo,float *hi){
    if(reciprocal>0){float edge=-a*reciprocal;if(edge>*lo)*lo=edge;}
    else if(reciprocal<0){float edge=-a*reciprocal;if(edge<*hi)*hi=edge;}
    else if(a<0)return FALSE;
    return *hi>*lo;
}
static void fill(Surface *s,Vertex a,Vertex b,Vertex c,U32 color,int texture){
    a=project(s,a);b=project(s,b);c=project(s,c);
    int x0=maxI(0,minI((int)a.p.x,minI((int)b.p.x,(int)c.p.x)));
    int x1=minI(s->w-1,maxI((int)a.p.x,maxI((int)b.p.x,(int)c.p.x)));
    int y0=maxI(0,minI((int)a.p.y,minI((int)b.p.y,(int)c.p.y)));
    int y1=minI(s->h-1,maxI((int)a.p.y,maxI((int)b.p.y,(int)c.p.y)));
    if(x0>x1||y0>y1)return;
    Vec d=sub(b.p,a.p),e=sub(c.p,a.p);
    float det=d.x*e.y-d.y*e.x;
    if(det>-.001f&&det<.001f)return;
    float dx=e.y/det,dy=-e.x/det,ex=-d.y/det,ey=d.x/det;
    BOOL fibre=texture==LASH_MAP||texture==ROOT_MAP||(texture==LOCK_MAP&&a.bounce<0&&b.bounce<0&&c.bounce<0);
    BOOL vertical=d.y*d.y+e.y*e.y>d.x*d.x+e.x*e.x;
    float du=vertical?dx:dy,dv=vertical?ex:ey;
    float ru=fibre&&du?1/du:0,rv=fibre&&dv?1/dv:0,rw=fibre&&du+dv?-1/(du+dv):0;
    float start=(float)x0+.5f-a.p.x;
    for(int y=y0;y<=y1;y++){
        float row=(float)y+.5f-a.p.y;
        float bu=start*dx+row*dy,bv=start*ex+row*ey;
        for(int x=x0;x<=x1;x++,bu+=dx,bv+=ex){
            float u=bu,v=bv,coverage=1;
            if(fibre){
                float lo=-.5f,hi=.5f;
                if(!clipFibre(u,ru,&lo,&hi)||!clipFibre(v,rv,&lo,&hi)||
                    !clipFibre(1-u-v,rw,&lo,&hi)||hi-lo<.035f)continue;
                float mid=.5f*(lo+hi);
                u+=du*mid;v+=dv*mid;coverage=hi-lo;
                if(texture==ROOT_MAP)coverage*=.38f;
            }else if(u<-.00001f||v<-.00001f||u+v>1.00001f)continue;
            int i=y*s->w+x;
            float z=a.p.z+d.z*u+e.z*v;
            // The cap may be closer than its aperture mesh. Test the
            // ray intersection against the final scene depth below.
            if(z<=s->depth[i]&&texture!=CORNEA_MAP)continue;
            float inv=1.f/z;
            U32 pixel=color;
            float diffuse=(a.light+(b.light-a.light)*u+(c.light-a.light)*v)*inv;
            float sheen=0;
            if(texture==LASH_MAP){
                sheen=(a.sheen+(b.sheen-a.sheen)*u+(c.sheen-a.sheen)*v)*inv;
            }else if(texture==EYE){
                pixel=eyeColor((a.u+(b.u-a.u)*u+(c.u-a.u)*v)*inv,
                               (a.v+(b.v-a.v)*u+(c.v-a.v)*v)*inv)|PERSON;
            }else if(texture>=FACE_MAP&&s->makeup){
                // Rest-space point on the deforming skin. Perspective-correct
                // interpolation keeps pores and landmarks attached to the mesh.
                sheen=(a.sheen+(b.sheen-a.sheen)*u+(c.sheen-a.sheen)*v)*inv;
                pixel=sampleMakeup(s->makeup,texture,
                    (a.u+(b.u-a.u)*u+(c.u-a.u)*v)*inv,
                    (a.v+(b.v-a.v)*u+(c.v-a.v)*v)*inv,
                    (a.bounce+(b.bounce-a.bounce)*u+(c.bounce-a.bounce)*v)*inv,
                    s->clay?NULL:&diffuse,&sheen)|PERSON;
                if(texture==HAIR_MAP&&sheen<0){
                    // Ease from the registered temple to opaque pigment
                    // per pixel instead of switching an entire triangle.
                    float x0mm=(a.u+(b.u-a.u)*u+(c.u-a.u)*v)*inv;
                    float y0mm=(a.v+(b.v-a.v)*u+(c.v-a.v)*v)*inv;
                    float z0mm=(a.bounce+(b.bounce-a.bounce)*u+(c.bounce-a.bounce)*v)*inv;
                    U32 skin=sampleMakeup(s->makeup,FACE_MAP,x0mm,y0mm,z0mm,NULL,NULL);
                    float weight=clamp(-sheen,0,1);
                    pixel=mixColor(pixel&0xffffff,skin,(int)(256*weight*weight*(3-2*weight)))|PERSON;
                    sheen=0;
                }
                // The corneal strip spans the entire head. Only the
                // two exposed globes should stop diffuse transmission.
                if(texture==CORNEA_MAP){
                    float localX=(a.u+(b.u-a.u)*u+(c.u-a.u)*v)*inv;
                    float localY=(a.v+(b.v-a.v)*u+(c.v-a.v)*v)*inv;
                    float q=(localX<0?-localX:localX)-s->makeup->eyeCenter;
                    if(localY<29||q*q>225||s->makeup->opening<.05f)pixel|=SKIN;
                    else{
                        float h=(a.bounce+(b.bounce-a.bounce)*u+(c.bounce-a.bounce)*v)*inv-s->makeup->eye;
                        Vec ray=add(s->forward,add(mul(s->right,(x+.5f-s->w*.5f)/s->focal),
                            mul(s->up,(s->h*.5f-y-.5f)/s->focal)));
                        traceEye(s->makeup,ray,localX,h,&z,&diffuse,&pixel);
                    }
                    if(z<=s->depth[i])continue;
                }else pixel|=SKIN;
            }else if(texture>=0&&texture<EYE){
                float scale=512.f*inv;
                int tx=(int)((a.u+(b.u-a.u)*u+(c.u-a.u)*v)*scale)&511;
                int ty=(int)((a.v+(b.v-a.v)*u+(c.v-a.v)*v)*scale)&511;
                pixel=materialColor(texture,color,tx,ty);
            }
            float sky=0;
            if(fibre&&coverage<1){
                if(!s->depth[i])sky=1-coverage;
                else{
                    float background=hairSample(s->bounce[i])?hairSky(s->bounce[i]):0;
                    sky=background*(1-coverage);
                    float alpha=coverage/(1-sky);
                    pixel=mixColor(s->pixels[i],pixel,(int)(256*alpha))|PERSON|SKIN;
                    diffuse=s->diffuse[i]+(diffuse-s->diffuse[i])*alpha;
                    if(hairSample(s->bounce[i]))sheen=alpha*sheen+(1-alpha)*(s->bounce[i]-PHOTO_FILL)/.75f;
                    else sheen*=alpha;
                }
            }
            s->diffuse[i]=diffuse;
            if(color&PERSON){
                if(texture==HAIR_MAP||texture==LOCK_MAP||texture==ROOT_MAP||texture==LASH_MAP)
                    s->bounce[i]=PHOTO_FILL+((int)(191*clamp(sheen,0,1))+.5f*sky)/256;
                // Calibrated hands and wrist rings share the face's
                // diffuse transport; keep the nail and knuckle tint.
                else if(texture>=FACE_MAP||(texture==PORE&&s->makeup&&(color&SKIN))){
                    s->bounce[i]=(texture==EAR_MAP?PHOTO_EAR:PHOTO_SKIN)-clamp(sheen,0,1);
                }
                else s->bounce[i]=(a.bounce+(b.bounce-a.bounce)*u+(c.bounce-a.bounce)*v)*inv;
            }else s->bounce[i]=0;
            s->pixels[i]=pixel;s->depth[i]=z;s->ids[i]=s->current;
        }
    }
}
void triangle(Surface *s,Vertex a,Vertex b,Vertex c,U32 color,int texture){
    ++s->triangles;
    Vertex input[3]={transform(s,a),transform(s,b),transform(s,c)};
    if(input[0].p.z>=.075f&&input[1].p.z>=.075f&&input[2].p.z>=.075f){
        fill(s,input[0],input[1],input[2],color,texture);return;
    }
    Vertex poly[4];int n=0;
    for(int i=0;i<3;i++){
        Vertex prev=input[(i+2)%3],v=input[i];
        if((prev.p.z>=.075f)!=(v.p.z>=.075f))poly[n++]=nearHit(prev,v);
        if(v.p.z>=.075f)poly[n++]=v;
    }
    for(int i=2;i<n;i++)fill(s,poly[0],poly[i-1],poly[i],color,texture);
}
