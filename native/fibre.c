#include "dynamics.h"

// Sample a curved, twisting fascicle at a material station. The same
// station is used for muscle, fascia, subcutaneous fat and dermis.
// Both displacement and its slope vanish at the bony attachments.
Vec fibreOffset(const FibreLayer *layer,float t,float c,float d,float radius){
    if(t<=0||t>=1)return vec(0,0,0);
    float u=4*t*(1-t),w=u*u;
    Vec move=mul(layer->pull,w);
    float projected=c*move.x+d*move.y;
    float twist=w*layer->twist;
    float sn=sine(twist),cs=cosine(twist)-1;
    // Shortening transports material toward the middle of the belly.
    // The side under tension moves axially as well as circumferentially.
    return vec(move.x+radius*(c*cs-d*sn),move.y+radius*(d*cs+c*sn),
        move.z*(1-2*t)-.68f*projected);
}
static FibreLayer blend(FibreLayer a,FibreLayer b,float t){
    return (FibreLayer){mixV(a.pull,b.pull,t),a.twist+t*(b.twist-a.twist)};
}
// Implicit first order shear coupling. A small relative motion is free
// to lag; collagen tethers take increasing load before the slip limit.
static FibreLayer follow(FibreLayer a,FibreLayer b,float limit,float delay,float dt){
    Vec d=sub(b.pull,a.pull);
    float twist=(b.twist-a.twist)*.045f;
    float strain=(dot(d,d)+twist*twist)/(limit*limit);
    float k=dt*(1+strain);
    FibreLayer next=blend(a,b,k/(delay+k));
    float remain=strain*delay*delay/((delay+k)*(delay+k));
    if(remain>1)next=blend(b,next,1/root(remain));
    return next;
}
static FibreLayer recruit(const LinkSystem *s,int joint,int parent,float side,float strength){
    const Motor *m=s->muscle+joint;
    Vec delta=sub(s->angle[joint],s->angle[parent]);
    Vec net=sub(m->positive,m->negative);
    float front=m->path[0].length?m->path[0].belly:m->positive.x;
    float back=m->path[1].length?m->path[1].belly:m->negative.x;
    float bulge=clamp(front+back+.37f*motorLevel(m),0,1);
    float curl=clamp(front-back+.27f*delta.x,-1,1);
    float lateral=clamp(net.y+.42f*delta.y+side*.32f*bulge,-1,1);
    float torsion=clamp(net.z+.66f*delta.z+.2f*side*curl,-1,1);
    Vec shift=vec(.0058f*lateral,.0075f*curl,.018f*bulge);
    return (FibreLayer){mul(shift,strength*s->breadth),strength*.235f*torsion};
}
void advanceFibres(LinkSystem *s,float dt){
    for(int k=0;k<2;k++){
        float side=k?1.f:-1.f;
        FibreLayer shoulder=recruit(s,SHOULDER_L+k,THORAX,side,1);
        FibreLayer elbow=recruit(s,ELBOW_L+k,SHOULDER_L+k,side,1);
        FibreLayer wrist=recruit(s,WRIST_L+k,ELBOW_L+k,side,.78f);
        FibreLayer hip=recruit(s,FEMUR_L+k,HIP_RING,side,1.17f);
        FibreLayer knee=recruit(s,TIBIA_L+k,FEMUR_L+k,side,1.13f);
        FibreLayer chest=recruit(s,THORAX,LUMBAR,side,1);
        FibreLayer neck=recruit(s,NECK,THORAX,side,.67f);
        // Biarticular groups couple the paired joints. Distal tissues
        // follow a portion of the neighbouring fascia across the hinge.
        FibreLayer target[]={blend(shoulder,elbow,.64f),blend(wrist,elbow,.27f),
            blend(hip,knee,.58f),blend(knee,hip,.16f),blend(chest,shoulder,.34f),
            blend(neck,shoulder,.41f)};
        advanceBands(s->field.side[k],target,dt);
    }
}
void advanceBands(FibreBand *bands,const FibreLayer *target,float dt){
    static const int adjacent[]={1,0,3,2,5,4};
    for(int i=0;i<FIBRE_REGIONS;i++){
        FibreBand *b=bands+i;
        b->muscle=blend(b->muscle,target[i],dt/(.012f+dt));
    }
    for(int i=0;i<FIBRE_REGIONS;i++){
        FibreBand *b=bands+i;
        FibreLayer driver=blend(b->muscle,bands[adjacent[i]].muscle,.12f);
        b->fascia=follow(b->fascia,driver,.006f,.026f,dt);
        // Share the 4 mm shear budget, including torsional displacement.
        b->fat=follow(b->fat,b->fascia,.0025f,.035f,dt);
        b->skin=follow(b->skin,b->fat,.0015f,.027f,dt);
    }
}
BOOL fibreTests(void){
    static LinkSystem s;
    setupLinks(&s,1,1);
    const float dt=1.f/240;
    FibreBand *b=&s.field.side[0][SOFT_UPPER];
    s.muscle[ELBOW_L].positive=vec(.8f,.42f,.4f);
    for(int i=0;i<16;i++)advanceFibres(&s,dt);
    if(!(b->muscle.pull.y>b->fascia.pull.y&&b->fascia.pull.y>b->fat.pull.y&&b->fat.pull.y>b->skin.pull.y&&
         b->skin.pull.y>0&&s.field.side[1][SOFT_UPPER].muscle.pull.y==0))return FALSE;
    Vec p=fibreOffset(&b->skin,.34f,0,1,.05f);
    if(!p.x||!p.y||!p.z)return FALSE;
    for(int i=0;i<2;i++){
        p=fibreOffset(&b->muscle,(float)i,1,0,.05f);
        if(dot(p,p))return FALSE;
    }
    s.muscle[ELBOW_L].positive=vec(0,0,0);
    for(int i=0;i<200;i++){
        advanceFibres(&s,dt);
        Vec slip=sub(b->skin.pull,b->fascia.pull);
        if(dot(slip,slip)>.00401f*.00401f)return FALSE;
        if(i==14&&b->skin.pull.y<=b->muscle.pull.y)return FALSE;
    }
    return dot(b->skin.pull,b->skin.pull)<1.e-10f;
}
