#include "dynamics.h"

static float absolute(float x){return x<0?-x:x;}
void setupLinks(LinkSystem *s,float width,float height){
    // Effective inertias about the standing axis (kg m^2), scaled by mass
    // and squared radius. These are reduced coordinates, not body volumes.
    static const float inertia[ROTORS]={
        .39f,.21f,.66f,.135f,.135f,.090f,.090f,.052f,.052f,.156f,.156f,.095f,.095f
    };
    *s=(LinkSystem){0};
    s->scale=clamp(width*width*width*width*height,.43f,2.4f);
    for(int j=0;j<ROTORS;j++)s->inverse[j]=1/(inertia[j]*s->scale);
}
void applyMoment(LinkSystem *s,int part,float angularImpulse){
    s->momentum[part]+=angularImpulse;
    s->applied+=angularImpulse;
}
float totalSpin(const LinkSystem *s){
    float sum=0;
    for(int i=0;i<ROTORS;i++)sum+=s->momentum[i];
    return sum;
}
typedef struct {int a,b;float stiffness,damping;} Joint;
static const Joint chain[]={
    {WRIST_L,ELBOW_L,156,4.7f},{WRIST_L+1,ELBOW_L+1,156,4.7f},
    {ELBOW_L,SHOULDER_L,174,6.3f},{ELBOW_L+1,SHOULDER_L+1,174,6.3f},
    {SHOULDER_L,THORAX,222,9.5f},{SHOULDER_L+1,THORAX,222,9.5f},
    {THORAX,LUMBAR,212,24},{LUMBAR,HIP_RING,244,26},
    {HIP_RING,FEMUR_L,190,18},{HIP_RING,FEMUR_L+1,190,18},
    {FEMUR_L,TIBIA_L,176,13},{FEMUR_L+1,TIBIA_L+1,176,13}
};
// Implicit spring/damper on relative velocity. Stiff joints do not
// require an explicit clamp on either link's angular momentum.
static void transmit(LinkSystem *s,const Joint *j,float dt){
    int a=j->a,b=j->b;
    float speed=s->momentum[a]*s->inverse[a]-s->momentum[b]*s->inverse[b];
    float diff=s->angle[a]-s->angle[b];
    float k=j->stiffness*s->scale,c=j->damping*s->scale+dt*k;
    float impulse=dt*(k*diff+c*speed)/(1+dt*c*(s->inverse[a]+s->inverse[b]));
    s->momentum[a]-=impulse;
    s->momentum[b]+=impulse;
}
void turnLinks(LinkSystem *s,float leftSupport,float rightSupport,float dt){
    for(int i=0;i<COUNT(chain);i++)transmit(s,chain+i,.5f*dt);
    for(int i=0;i<2;i++){
        int j=TIBIA_L+i;
        float contact=clamp(i?rightSupport:leftSupport,0,1);
        // Only a planted shoe can exchange yaw momentum with the ground.
        float torque=-s->scale*(125*s->angle[j]+43*s->momentum[j]*s->inverse[j]);
        float limit=contact*62*s->scale;
        s->ankle[i]=clamp(torque*clamp(2*contact,0,1),-limit,limit);
        float impulse=s->ankle[i]*dt;
        s->momentum[j]+=impulse;
        s->ground+=impulse;
    }
    for(int i=COUNT(chain)-1;i>=0;i--)transmit(s,chain+i,.5f*dt);
    for(int i=0;i<ROTORS;i++)s->angle[i]+=dt*s->momentum[i]*s->inverse[i];
}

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
    LinkSystem a,b;
    setupLinks(&a,1,1);setupLinks(&b,.91f,.95f);
    const float dt=1.f/240;
    applyMoment(&a,WRIST_L,1.6f);applyMoment(&b,SHOULDER_L+1,-1.6f);
    for(int k=0;k<240;k++){
        turnLinks(&a,0,0,dt);turnLinks(&b,0,0,dt);
        if(absolute(totalSpin(&a)-1.6f)>.00004f||absolute(totalSpin(&a)+totalSpin(&b))>.00006f)return FALSE;
        if(k==24&&!(a.angle[ELBOW_L]>a.angle[THORAX]&&a.angle[THORAX]>a.angle[HIP_RING]&&a.angle[HIP_RING]>0))return FALSE;
    }
    setupLinks(&a,1,1);applyMoment(&a,SHOULDER_L,2.2f);
    for(int k=0;k<850;k++){
        turnLinks(&a,k<70?0:.5f,k<70?1:.5f,dt);
        if(k<70&&a.ankle[0])return FALSE;
        if(absolute(totalSpin(&a)-a.applied-a.ground)>.0001f)return FALSE;
    }
    if(absolute(totalSpin(&a))>.018f||absolute(a.angle[THORAX])>.006f)return FALSE;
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
