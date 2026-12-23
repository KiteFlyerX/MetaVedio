#include "dynamics.h"

static float absolute(float x){return x<0?-x:x;}

// Contact against a locally curved sleeve. A shared approach distance
// closes the nearest pads first. Re-solve after each change of wrist tilt
// or load, without prescribing a fixed percentage for any finger.
typedef struct {float x,gap,k,limit;} PadGeometry;
static const PadGeometry padShape[PATCHES]={
    {-.032f,.0009f,3630,39},{-.026f,.0005f,3040,32},
    {-.008f,0,3310,35},{.010f,.0007f,2650,27},{.027f,.0019f,1900,19},
    {0,.0003f,8600,102}
};
static float reaction(int i,float depth,float tilt){
    const PadGeometry *p=padShape+i;
    return clamp((depth-p->gap-p->x*tilt)*p->k,0,p->limit);
}
void grasp(HandLoad *h,float desired,float tilt,float travel,float mu,float pull,float dt){
    float lo=-.004f,hi=.019f;
    tilt=clamp(tilt,-.10f,.10f);
    // The normal constraint is unilateral, including during a pull.
    // Tangential traction can only come from a closed, frictional grip.
    for(int k=0;desired>0&&k<17;k++){
        float mid=.5f*(lo+hi),sum=0;
        for(int i=0;i<PATCHES;i++)sum+=reaction(i,mid,tilt);
        if(sum<desired)lo=mid;
        else hi=mid;
    }
    h->closure=desired>0?.5f*(lo+hi):0;
    h->normal=h->shear=h->traction=h->offset=h->dragOffset=0;
    for(int i=0;i<PATCHES;i++){
        FingerPad *p=h->pad+i;
        const PadGeometry *g=padShape+i;
        float n=desired>0?reaction(i,h->closure,tilt):0;
        p->pressure=n;
        p->lateral=g->x;
        p->compression=n/g->k;
        // Use the same slip law as the fabric. Smaller pads have lower
        // tangential stiffness. The second tangent shares the friction cone.
        float elastic=clamp(g->k/4100,.36f,1);
        p->shear=pressPad(&p->surface,n,travel*elastic,dt,mu);
        float room=mu*mu*n*n-p->shear*p->shear;
        p->traction=clamp(pull*g->k*.42f,0,root(clamp(room,0,30000)));
        h->normal+=n;h->shear+=p->shear;h->traction+=p->traction;
        h->offset+=g->x*n;
        h->dragOffset+=g->x*p->traction;
    }
}

BOOL dynamicsTests(void){
    if(!driveTests())return FALSE;
    const float dt=1.f/240;
    HandLoad h={0};
    grasp(&h,4,0,0,.55f,0,dt);
    if(!h.pad[MIDDLE_PAD].pressure||h.pad[LITTLE_PAD].pressure)return FALSE;
    grasp(&h,96,.028f,.0007f,.55f,.012f,dt);
    if(absolute(h.normal-96)>.003f||h.traction<=0)return FALSE;
    for(int i=0;i<PATCHES;i++){
        FingerPad *p=h.pad+i;
        if(p->pressure<=0||p->shear*p->shear+p->traction*p->traction>.3025f*p->pressure*p->pressure+.0002f)return FALSE;
    }
    float pinky=h.pad[LITTLE_PAD].pressure;
    grasp(&h,96,-.028f,.004f,.55f,0,dt);
    if(h.pad[LITTLE_PAD].pressure<=pinky||!h.pad[LITTLE_PAD].surface.sliding)return FALSE;
    grasp(&h,0,0,1,.55f,1,dt);
    return h.normal==0&&h.traction==0&&h.shear==0;
}
