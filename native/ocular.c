#include "mesh.h"

// All distances are in the neutral head frame in millimetres. The pupil
// guide is a search prior. A dark upper lash must not pull the centre of
// rotation up when the photographed eye is only partly open.
static float sq(float a){return a*a;}
static float mag(float a){return a<0?-a:a;}
static float ease(float a){a=clamp(a,0,1);return a*a*(3-2*a);}
static int luma(U32 c){return (int)(((c>>16)+2*((c>>8)&255)+(c&255))/4);}
static U32 frontal(const Makeup *m,float x,float h){
    const Projection *a=m->map;
    float u=a->u-x*m->eyeSpan;
    return readPortrait(a,u,a->v-h*a->scale+(u-a->u)*m->tilt);
}
static Iris locate(const Makeup *m,int sign){
    Iris eye={0};
    float x0=sign*m->eyeCenter;
    int light=0,dark=255;
    // Always use the same resolution to locate the pupils. A switch to
    // the original texture for a close-up cannot change the socket shape.
    Projection p=m->map[0];p.pixels=m->hairGuide;p.side=PHOTO_SIDE;
    if(!p.pixels)return eye;
    float u=p.u-x0*m->eyeSpan,v=p.v+(u-p.u)*m->tilt;
    int samples[11][21];
    for(int j=-5;j<=5;j++)for(int i=-10;i<=10;i++){
        int y=luma(readPortrait(&p,u-i*m->eyeSpan,v-j*p.scale));
        samples[j+5][i+10]=y;
        light=maxI(light,y);dark=minI(dark,y);
    }
    if(light-dark<39)return eye;
    float mass=0,dx=0,dz=0,threshold=.57f*dark+.43f*light;
    for(int j=-5;j<=5;j++)for(int i=-10;i<=10;i++){
        float w=clamp(threshold-samples[j+5][i+10],0,128);
        w*=1-.55f*sq(j*.2f);
        mass+=w;dx+=i*w;dz+=j*w;
    }
    if(mass<110)return eye;
    eye.valid=TRUE;
    eye.x=x0+clamp(dx/mass,-2.9f,2.9f);
    eye.z=clamp(dz/mass-.32f,-2.5f,2.f);
    eye.radius=clamp(.18f*m->eyeCenter,5.15f,6.2f);
    return eye;
}

static Vec localVector(const Makeup *m,Vec p){
    return vec(dot(m->inverse[0],p),dot(m->inverse[1],p),dot(m->inverse[2],p));
}
// The optical axis travels 10.9 mm to the iris. Sight lines share
// a fixation point, but retain the calibrated rest pose at infinity.
static float fixation(float gaze,float offset,float metres){
    if(!(metres>0))return gaze;
    float parallax=10.9f*offset/(1000*clamp(metres,.52f,10000));
    return clamp(gaze-clamp(parallax,-.64f,.64f),-4.2f,4.2f);
}
void fitEyes(Rig *r,float opening){
    Makeup *m=r->makeup;
    // Invert the complete head transform, including asymmetric scaling.
    // The optical system uses local mm and stays fixed during camera cuts.
    Vec origin=world(r,vec(0,0,0));
    Vec x=sub(world(r,vec(1,0,0)),origin);
    Vec y=sub(world(r,vec(0,1,0)),origin);
    Vec z=sub(world(r,vec(0,0,1)),origin);
    float inv=1/dot(x,cross(y,z));
    m->inverse[0]=mul(cross(y,z),inv);
    m->inverse[1]=mul(cross(z,x),inv);
    m->inverse[2]=mul(cross(x,y),inv);
    m->camera=mul(localVector(m,sub(r->eye,origin)),1000);
    m->key=unit(localVector(m,r->light));
    m->opening=ease((opening-.20f)/.80f);
    m->aperture=clamp(r->features->lid*.6f,5,7);
    m->gazeX=r->expression.gazeX;m->gazeZ=r->expression.gazeZ;
    m->squint=r->expression.squint;
    BOOL manual=r->preview&&(r->preview->aim||r->preview->x||r->preview->z);
    float focus=manual?0:r->expression.focusMeters;
    for(int side=0;side<2;side++){
        Iris *eye=m->iris+side;
        *eye=locate(m,side?1:-1);
        if(!eye->valid)continue;
        const Muscles *a=&r->expression.muscle[side];
        eye->squeeze=clamp(.72f*a->orbital+.27f*a->zygomatic+.17f*a->corrugator,-.7f,1);
        eye->lift=clamp(.41f*a->frontalis-.12f*a->corrugator,-.4f,.58f);
        eye->aimX=fixation(m->gazeX,eye->x*r->scale.x,focus);
        eye->axis=unit(vec(eye->aimX,10.9f,m->gazeZ));
        eye->right=unit(cross(eye->axis,vec(0,0,1)));
        eye->up=cross(eye->right,eye->axis);
        eye->pigment=mixColor(frontal(m,eye->x-3.2f,eye->z),frontal(m,eye->x+3.2f,eye->z),128);
        eye->sclera=mixColor(frontal(m,eye->x-8,eye->z),frontal(m,eye->x+8,eye->z),128);
        Vec view=unit(sub(r->eye,world(r,vec(.001f*eye->x,.073f,.001f*m->eye))));
        Vec half=unit(add(view,r->light));
        // A catchlight travels across the cornea with the light and
        // camera, independently of the iris and the painted skin.
        eye->glintX=7.6f*(half.x*r->cs+half.y*r->sn);
        eye->glintZ=7.6f*half.z;
    }
    m->spark=ease((m->profile-.30f)*2)*ease((r->cs*r->light.y-r->sn*r->light.x+.15f)*2);
}
typedef struct {float t,weight,meet,low,high;} Margins;
static Margins margins(const Makeup *m,const Iris *eye,float x){
    float t=(mag(x)-mag(eye->x))/15.2f;
    float q=clamp(1-t*t,0,1);
    float weight=ease((1.17f-mag(t))/.34f);
    float outer=ease((t-.24f)*1.56f);
    float corner=outer*(.76f*eye->squeeze+.24f*(1-m->opening));
    float meet=eye->z-.35f+1.05f*t-2.7f*q+corner+.46f*eye->squeeze*q;
    float offset=eye->z+1.05f*t-.25f+corner;
    float arc=.61f*q+.39f*root(q);
    // The upper tarsus follows vertical gaze. Cheek contraction raises
    // the lower lid, especially at its lateral end. The medial canthus
    // remains attached to the nasal wall.
    float gaze=eye->aimX*(eye->x<0?-1.f:1.f);
    float upper=offset+m->aperture*arc*(.93f-.13f*t)*(1-.18f*m->squint);
    float lower=offset-m->aperture*arc*(.76f+.08f*t)*(1-.12f*m->squint);
    upper+=q*(.41f*m->gazeZ+eye->lift-.62f*eye->squeeze+.19f*t*gaze);
    lower+=q*(.12f*m->gazeZ+(.89f+.27f*t)*eye->squeeze-.095f*t*gaze);
    return (Margins){t,weight,meet,meet+(lower-meet)*m->opening,meet+(upper-meet)*m->opening};
}
// The equatorial skin ring crosses both pupils. Use its *unposed* depth
// to anchor the two pivots, independent of gaze, blinking and light.
void anchorEye(Makeup *m,Vec a,Vec b){
    Iris *eye=m->iris+(b.x>0);
    if(!eye->valid||a.x>eye->x||b.x<eye->x||b.x<=a.x||a.y<29)return;
    float y=a.y+(b.y-a.y)*(eye->x-a.x)/(b.x-a.x);
    // Anchor at the globe pivot, behind the photographed iris. Without
    // a depth correction the forward cap widens the projected eye span.
    float inset=clamp(.018f*eye->x,-.6f,.6f);
    eye->center=vec(eye->x-inset,y-8.85f,m->eye+eye->z);
}
// Intersect from a point already near the eyelid, avoiding cancellation
// when a telephoto shot puts the camera thousands of mm from the globe.
static float sphereHit(Vec p,Vec dir,float radius){
    float along=dot(p,dir);
    Vec nearest=sub(p,mul(dir,along));
    float q=radius*radius-dot(nearest,nearest);
    return q>0?-along-root(q):1000.f;
}
void traceEye(const Makeup *m,Vec ray,float x,float h,float *depth,float *diffuse,U32 *color){
    const Iris *eye=m->iris+(x>0);
    if(!eye->valid||eye->center.y<1||m->profile<.27f)return;
    Margins lid=margins(m,eye,x);
    float t=clamp(.5f+.5f*h/m->aperture,0,1);
    float gap=lid.high-lid.low;
    float show=ease((m->profile-.27f)/.38f)*ease((.84f-mag(lid.t))/.25f);
    show*=ease(gap*t/1.6f)*ease(gap*(1-t)/2.1f);
    if(show<=0)return;
    // The moving skin ring acts as an aperture. The globe cannot
    // project onto the lids, and no second silhouette is emitted.
    Vec d=localVector(m,ray);
    float length=root(dot(d,d));
    Vec dir=mul(d,1/length);
    float mm=1000/(*depth);
    Vec p=add(sub(m->camera,eye->center),mul(d,mm));
    float hit=sphereHit(p,dir,12.1f);
    if(mag(hit)>10)return;
    // A smaller sphere centred on the rotated optical axis defines
    // the clear cornea. It meets the sclera near the edge of the iris.
    Vec cap=mul(eye->axis,5.38f);
    float front=sphereHit(sub(p,cap),dir,7.8f);
    BOOL clear=front<hit;
    if(clear)hit=front;
    Vec contact=add(p,mul(dir,hit));
    Vec normal=unit(clear?sub(contact,cap):contact);
    float view=clamp(-dot(normal,dir),0,1);
    show*=ease(view/.36f)*ease((10-mag(hit))/.4f);
    if(show<=0)return;
    // Refract the camera ray through the clear dome into the iris plane.
    float eta=.748f;
    Vec inside=add(mul(dir,eta),mul(normal,eta*view-root(1-eta*eta*(1-view*view))));
    float dist=(dot(contact,eye->axis)-10.34f)/clamp(-dot(inside,eye->axis),.1f,1);
    Vec iris=add(contact,mul(inside,dist));
    float u=dot(iris,eye->right),v=dot(iris,eye->up);
    float radius=root(u*u+v*v);
    float limbus=clear?ease((eye->radius+.08f-radius)/1.02f):0;
    // Keep the photographed vessels and colour without dragging a
    // second pupil across the whites as the eye turns.
    float lateral=dot(contact,eye->right);
    float col=(lateral<0?-1.f:1.f)*clamp(mag(lateral),7.25f,10.3f);
    U32 white=frontal(m,eye->x+col,eye->z+clamp(dot(contact,eye->up),-1.9f,1.9f));
    U32 paint=mixColor(mixColor(eye->sclera,white,144),0xd9d2c8,55);
    paint=mixColor(paint,0x995855,(int)(53*ease((mag(lateral)-7)/5)));
    if(limbus>0){
        U32 sample=frontal(m,eye->x+u,eye->z+clamp(v,-3.45f,3.35f));
        float clip=ease((luma(sample)-luma(eye->pigment)-22)/70.f);
        U32 fibre=mixColor(sample,eye->pigment,(int)(44+196*clip));
        float radial=sine(53*u/(radius+.03f)+37*v/(radius+.03f));
        fibre=mixColor(fibre,0xcaa886,(int)((6+5*radial)*ease((radius-1.9f)*.7f)));
        float rim=ease((radius-eye->radius+1.3f)/.82f);
        fibre=mixColor(fibre,0x211719,(int)(78*rim));
        float pupil=2.26f-.46f*clamp(dot(m->key,eye->axis),0,1);
        fibre=mixColor(fibre,0x100e12,(int)(178*ease((pupil+.31f-radius)/.62f)));
        paint=mixColor(paint,fibre,(int)(256*limbus));
    }
    float shade=ease(1-gap*(1-t)/2.9f);
    paint=mixColor(paint,0x301d1c,(int)(58*shade));
    Vec half=unit(sub(m->key,dir));
    float spec=ease((dot(normal,half)-.992f)*125)*(clear?1.f:.06f);
    float sky=ease((normal.z-.12f)*3)*ease((.71f-normal.z)*4);
    paint=mixColor(paint,0xfff7ec,(int)((166*spec+18*sky)*ease((1-t)*6)));
    // Keep the photographed lash shadow and iris fibres around the
    // limbus. As gaze moves, expose more of the refracted pigment.
    float motion=ease((mag(eye->aimX)+mag(m->gazeZ))*.46f);
    float blend=.38f+.35f*motion+.15f*limbus;
    *color=mixColor(*color&0xffffff,paint,(int)(256*show*blend))|PERSON;
    *diffuse+=show*(dot(m->key,normal)+.13f*normal.z-*diffuse);
    float distance=mm+show*hit/length;
    if(distance>0)*depth=1000/distance;
}
// Exercise the complete calibration and manual-override paths on a pair
// of symmetric pupils. No project, current frame or photo cache required.
static BOOL focusTest(void){
    U32 *pixels=allocate(PHOTO_PIXELS*sizeof(U32));
    for(int y=0;y<PHOTO_SIDE;y++)for(int x=0;x<PHOTO_SIDE;x++){
        float dx=mag(x-128.f)-31.f;
        pixels[y*PHOTO_SIDE+x]=sq(dx)+sq(y-128.f)<25?0x201913:0xb7a48e;
    }
    Makeup m={0};Features f={0};Rig r={0};
    Projection *p=m.map;
    p->pixels=m.hairGuide=pixels;p->side=PHOTO_SIDE;p->scale=1;
    p->u=p->v=128.5f;m.eyeSpan=1;m.eyeCenter=31;m.eye=110;
    r.makeup=&m;r.features=&f;r.scale=vec(1,1,1);r.cs=1;
    r.eye=vec(0,1,.11f);r.light=vec(0,1,0);f.lid=10;
    fitEyes(&r,1);
    Iris *a=m.iris,*b=m.iris+1;
    BOOL ok=a->valid&&b->valid&&!a->aimX&&!b->aimX;
    Margins open=margins(&m,a,a->x);
    r.expression.focusMeters=1;
    fitEyes(&r,1);
    float gaze=a->aimX;
    ok=ok&&gaze>.32f&&gaze<.36f&&mag(a->aimX+b->aimX)<.01f;
    r.expression.focusMeters=.05f;
    r.expression.muscle[0].orbital=.83f;
    fitEyes(&r,1);
    Margins left=margins(&m,a,a->x),right=margins(&m,b,b->x);
    ok=ok&&a->aimX>gaze&&a->aimX<=.64f&&b->aimX>=-.64f&&
        left.low>open.low&&left.high<open.high&&mag(right.low-open.low)<.01f;
    EyePreview manual={0};manual.aim=TRUE;r.preview=&manual;
    fitEyes(&r,1);
    ok=ok&&!a->aimX&&!b->aimX;
    r.expression.gazeX=3;
    fitEyes(&r,0);
    left=margins(&m,a,a->x);
    ok=ok&&a->aimX==3&&b->aimX==3&&left.high==left.low;
    release(pixels);
    return ok;
}
static BOOL lidTest(void);
BOOL globeTest(void){
    if(!focusTest()||!lidTest())return FALSE;
    if(fixation(1,32,0)!=1||fixation(0,32,1)>=fixation(0,32,2)||
       fixation(0,32,.01f)<-.641f||fixation(0,-32,.01f)!=-fixation(0,32,.01f))return FALSE;
    // Look straight down either optical axis. The 7.8 mm cap must sit
    // in front of the sclera. Closing the eye must block it altogether.
    const U32 texels[4]={0x6a4932,0x6a4932,0x6a4932,0x6a4932};
    Makeup m={0};
    m.map[0].pixels=texels;m.map[0].side=2;
    m.inverse[0]=vec(1,0,0);m.inverse[1]=vec(0,1,0);m.inverse[2]=vec(0,0,1);
    m.eye=110;m.profile=1;m.aperture=6;m.key=vec(0,1,0);
    for(int j=0;j<2;j++){
        float x=j?31.f:-31.f;
        Iris *eye=m.iris+j;
        eye->valid=TRUE;eye->x=x;eye->radius=5.7f;
        eye->axis=m.key;eye->right=m.inverse[0];eye->up=m.inverse[2];
        anchorEye(&m,vec(x-1,78.85f,110),vec(x+1,78.85f,110));
        m.camera=vec(eye->center.x,1080,110);
        float z=1,light=0;
        U32 color=0;
        m.opening=1;
        traceEye(&m,vec(0,-1,0),x,0,&z,&light,&color);
        if(!(z>1.003f&&z<1.004f&&light>.9f))return FALSE;
        m.opening=0;z=1;light=0;color=0;
        traceEye(&m,vec(0,-1,0),x,0,&z,&light,&color);
        if(z!=1||light||color)return FALSE;
    }
    return TRUE;
}
// In the inner canthus a small mound of tissue borders the tear lake.
// Use the same attachment in the geometry and in the wet surface pass.
static float caruncle(const Makeup *m,Margins a,float h){
    float center=a.low+.43f*(a.high-a.low);
    return m->opening*ease(1-sq((a.t+.79f)/.174f)-sq((h-center)/1.86f));
}
static float foldLevel(const Makeup *m,const Iris *eye,float t){
    float arch=clamp(1-t*t,0,1);
    return 2.35f+1.82f*arch+.7f*t+1.15f*(1-m->opening)-.31f*eye->lift;
}
// Contact envelope of the same two spheres that traceEye intersects.
// The sclera sets the base and the rotating clear cap lifts the lid.
static float eyeSurface(const Iris *eye,float x,float z){
    Vec p=sub(vec(x,0,z),eye->center);
    float sclera=root(clamp(146.41f-p.x*p.x-p.z*p.z,0,146.41f));
    Vec c=mul(eye->axis,5.38f);
    float dome=c.y+root(clamp(60.84f-sq(p.x-c.x)-sq(p.z-c.z),0,60.84f));
    return eye->center.y+(dome>sclera?dome:sclera);
}
void shapeEye(const Makeup *m,Vec *point,float h){
    float x=point->x*1000;
    const Iris *eye=m->iris+(x>0);
    if(mag(x-eye->x)>18||eye->center.y<=0)return;
    Margins a=margins(m,eye,x);
    float gap=m->aperture;
    float w=a.weight*ease((14-mag(h))/(14-gap));
    float s=clamp(.5f+.5f*h/gap,0,1);
    float z=a.low+(a.high-a.low)*s+h-clamp(h,-gap,gap);
    float y=1000*point->z-m->eye;
    y+=(z-y)*w;
    point->z=.001f*(m->eye+y);
    // At the corners the orbital wall takes over from the sphere. In the
    // central zone place both lids on the actual rotating corneal dome.
    float dx=mag(x)-mag(eye->x),dz=y-eye->z;
    float cap=clamp(1-sq(dx/14.f)-sq(dz/13.f),0,1);
    float depth=(3.45f+.22f*dx)*cap;
    float contact=ease((115-sq(x-eye->center.x)-sq(dz))/76.f);
    float surface=eyeSurface(eye,x,m->eye+y)-1000*point->y;
    depth+=contact*clamp(surface-depth,-3.8f,3.8f);
    // Turn the free edge back into the eye. The upper lid is thicker
    // and the supratarsal fold follows its movement during a blink.
    float d=mag(h)-gap;
    float rim=ease(1-mag(d-.46f)/(d<.46f?1.54f:3.32f));
    float level=foldLevel(m,eye,a.t);
    float fold=ease(1-mag(d-level)/(h>0?1.89f:2.55f));
    float tarsus=(h>0?1.64f:1.22f)*rim-(h>0?.68f:.21f)*fold;
    float width=ease((1.12f-mag(a.t))/.35f);
    float close=1-m->opening;
    // When the lids meet the compressed rows form one continuous cover.
    // Do not expose a ring of bare cornea above or below the seam.
    float skin=close*ease((2.9f-d)/3)*.94f;
    depth+=width*(skin+tarsus*m->opening);
    depth+=.74f*caruncle(m,a,y);
    depth-=.43f*ease(1-sq((a.t+.67f)/.25f)-sq((d-2.8f)/2.5f));
    // Shortening of the lateral orbicularis rolls the lower margin
    // forward and gathers the skin toward the outer corner.
    float press=clamp(eye->squeeze+.33f*(1-m->opening),0,1);
    float lateral=ease((a.t-.30f)*1.4f);
    float band=ease(1-mag(d-1.65f)/3.4f);
    depth+=press*band*(h<0?.62f:.19f)*width*m->opening;
    if(h>0)depth+=.44f*ease(1-sq((d-1.6f)/2.1f))*width*m->opening;
    point->x-=.00058f*(x<0?-1.f:1.f)*press*w*lateral;
    point->y+=.001f*w*depth;
}

// Both lids must roll over the actual cap through a blink, including
// when the corneal apex is displaced by an eccentric fixation.
static BOOL lidTest(void){
    Makeup m={0};
    m.eye=110;m.aperture=6;
    for(int j=0;j<2;j++){
        float side=j?1.f:-1.f,x=31*side;
        Iris *eye=m.iris+j;
        eye->valid=TRUE;eye->x=x;
        anchorEye(&m,vec(x-1,78.85f,110),vec(x+1,78.85f,110));
        for(int gaze=-1;gaze<=1;gaze++){
            eye->aimX=3.4f*gaze;eye->axis=unit(vec(eye->aimX,10.9f,0));
            float apex=eyeSurface(eye,eye->center.x,110);
            if(gaze?apex>=83.1f:mag(apex-83.18f)>.001f)return FALSE;
            float prior=-1;
            for(int step=0;step<=8;step++){
                m.opening=step*.125f;
                Vec high=vec(x*.001f,.07885f,.116f),low=vec(x*.001f,.07885f,.104f);
                shapeEye(&m,&high,6);
                shapeEye(&m,&low,-6);
                float gap=high.z-low.z;
                if(gap<=prior||(!step&&(mag(gap)>.00001f||mag(high.y-low.y)>.00001f)))return FALSE;
                prior=gap;
                if(high.y*1000<eyeSurface(eye,x,high.z*1000)+.38f||
                   low.y*1000<eyeSurface(eye,x,low.z*1000)+.38f)return FALSE;
                Margins a=margins(&m,eye,x-side*12);
                float tear=caruncle(&m,a,a.low+.43f*(a.high-a.low));
                if(mag(tear-m.opening)>.01f||caruncle(&m,margins(&m,eye,x+side*12),0))return FALSE;
            }
        }
    }
    return TRUE;
}

// Short tapered fibres grow from the actual posed margin. Their roots
// travel with the lids and never depend on a light or camera direction.
void lidLashes(Rig *r,Vec start,Vec end,int upper,int index){
    const Makeup *m=r->makeup;
    const Iris *eye=m->iris+(end.x>0);
    if(!eye->valid||(!upper&&m->opening<.01f))return;
    float x=500*(start.x+end.x);
    float t=(mag(x)-mag(eye->x))/15.2f;
    if(t<-.70f||t>.98f)return;
    float coverage=ease((r->projectedHead-210)*.002f);
    U32 seed=index*5893u+(upper?781u:465u)+(U32)m->frontId;
    int count=upper?3:1;
    float lean=random01(&seed)*.22f;
    for(int j=0;j<count;j++){
        float span=.68f+.32f*random01(&seed),turn=random01(&seed);
        Vec base=mixV(start,end,(j+.13f+.71f*random01(&seed))/count);
        float width=upper?.000078f:.000052f;
        float k=(x<0?-1.f:1.f)*(.18f+.48f*t+lean+.12f*(turn-.5f));
        float rise=upper?(.31f*m->opening-.49f):-.32f;
        float curl=upper?.19f+.16f*turn:-.11f;
        float length=(upper?.0049f:.00255f)*span*ease((t+.93f)*2.4f)*ease((1.34f-t)*2.1f);
        if(!upper)length*=ease(m->opening*3);
        Vec mid=add(base,mul(vec(k*.48f,.53f,rise*.55f-.15f*curl),length));
        Vec tip=add(base,mul(vec(k,.95f,rise+curl),length));
        Vec widthV=vec(width,0,.45f*width);
        Vec n=vec(.18f*k,.8f,.35f);
        Vertex a=sample(r,sub(base,widthV),n,0,0),b=sample(r,add(base,widthV),n,0,0);
        Vertex c=sample(r,sub(mid,mul(widthV,.70f)),n,0,0),d=sample(r,add(mid,mul(widthV,.70f)),n,0,0);
        Vertex e=sample(r,tip,n,0,0);
        // Narrow fibres cover only a fraction of a pixel in medium shots.
        a.bounce=b.bounce=c.bounce=d.bounce=e.bounce=PHOTO_FILL+.012f;
        U32 color=mixColor(m->hair,m->skin,(int)((upper?108:157)-49*coverage));
        emit(r,a,b,d,color,SOLID);
        emit(r,a,d,c,color,SOLID);
        emit(r,c,d,e,color,SOLID);
    }
}

U32 shadeEye(const Makeup *m,U32 skin,float x,float y,float z,int part){
    const Iris *eye=m->iris+(x>0);
    if(!eye->valid||mag(x-eye->x)>18)return skin;
    Margins a=margins(m,eye,x);
    float h=z-m->eye,close=1-m->opening;
    float mask=a.weight*ease((y-29)/14);
    float frontalView=ease((m->profile-.25f)/.34f);
    float rim=mag(h)-m->aperture;
    if(part==FACE_MAP){
        // Outside the opening the coordinates remain attached to the
        // moving skin. Do not interpolate the globe's posed Z into it.
        float w=close*ease((6-rim)/4);
        float source=(h>0?1.f:-1.f)*(7.95f+.55f*rim);
        if(w>0)skin=mixColor(skin,frontal(m,x,source),(int)(256*mask*w));
        float line=ease((1.37f-rim)*.87f)*ease((1.01f-mag(a.t))/.32f);
        if(h>0){
            float crease=ease(1-sq((rim-foldLevel(m,eye,a.t))/.98f));
            skin=mixColor(skin,0x462522,(int)(39*mask*crease*m->opening));
        }
        return mixColor(skin,mixColor(m->hair,0x41221b,152),(int)(mask*w*line*(h>0?179:94)));
    }
    float t=clamp(.5f+.5f*h/m->aperture,0,1);
    h+=a.weight*(a.low+(a.high-a.low)*t-h);
    float dUpper=mag(h-a.high);
    // Extend the photographed eyelid down over the globe. Its neutral
    // texture lies beyond the lash line, so a closed eye has no residual
    // pupil or sclera even from a steep side view.
    if(close>0){
        float d=h<a.low?a.low-h:h>a.high?h-a.high:0;
        float coverage=ease((9-d)/4)*mask*close;
        float source=h<a.low?-7.4f-d*.40f:7.2f+d*.42f;
        U32 tissue=frontal(m,x,source);
        skin=mixColor(skin,tissue,(int)(256*coverage));
    }
    if(m->opening>.001f&&h>=a.low&&h<=a.high&&frontalView>0){
        // Undo the rotation of a 12 mm globe, then sample the iris in its
        // rest coordinates. The two lid rims clip it in posed coordinates.
        float dx=x-eye->x,dz=h-eye->z;
        float depth=root(clamp(144-dx*dx-dz*dz,0,144));
        float gx=eye->aimX/12,gz=m->gazeZ/12;
        float u=dx*root(1-gx*gx)-depth*gx;
        float v=dz*root(1-gz*gz)-depth*gz;
        float iris=ease((eye->radius+.65f-root(u*u+v*v))/.98f);
        float moving=ease((mag(eye->aimX)+mag(m->gazeZ))/.9f);
        U32 globe=frontal(m,x,h);
        if(moving>0){
            U32 sclera=frontal(m,eye->x+(dx<0?-8.4f:8.4f),eye->z-.4f);
            float patch=ease((eye->radius+2.6f-mag(dx))/2.2f);
            globe=mixColor(globe,sclera,(int)(247*patch*moving));
            globe=mixColor(globe,frontal(m,eye->x+u,eye->z+v),(int)(256*iris*moving));
        }
        float catchlight=ease(1-sq((dx-eye->glintX)/.95f)-sq((dz-eye->glintZ)/.79f));
        globe=mixColor(globe,0xfff8e9,(int)(200*m->spark*catchlight*iris*ease(dUpper)));
        float shade=ease((1.6f-dUpper)*.78f);
        globe=mixColor(globe,0x291218,(int)(36*shade));
        skin=mixColor(skin,globe,(int)(256*frontalView*mask));
    }
    float line=ease((.81f-dUpper)/.78f)*ease((1.02f-mag(a.t))/.34f);
    float lash=(.11f+.71f*close)*line;
    skin=mixColor(skin,mixColor(m->hair,0x291218,136),(int)(256*mask*lash));
    if(m->opening>.03f){
        float inner=caruncle(m,a,h);
        float water=ease((.68f-mag(h-a.low-.28f))/.63f)*ease((.98f-mag(a.t))/.28f);
        float spec=ease(1-mag(x-eye->x-eye->glintX)/4)*m->spark;
        float show=mask*m->opening*frontalView;
        skin=mixColor(skin,0xbc645f,(int)(139*show*inner));
        float glint=ease(1-sq((h-a.low-.54f)/.55f)-sq((a.t+.737f)/.063f));
        skin=mixColor(skin,0xffdfcf,(int)((64+100*m->spark)*show*glint));
        skin=mixColor(skin,0xffebdc,(int)((30+110*spec)*show*water));
    }
    return skin;
}
