#include "dynamics.h"

// Attachment acceleration and gravity cancel in free flight. Increasing
// contact damps motion, leaving a finite allowance for tangential slip.
void advanceDrape(Vec *drift,Vec *rate,Vec impulse,float force,float dt){
    float pressure=force/(force+140);
    float spring=690+pressure*1200,damping=32+pressure*56;
    impulse.z-=9.81f*dt;
    Vec free=sub(add(*rate,mul(impulse,.39f)),mul(*drift,dt*spring));
    *rate=mul(free,1/(1+dt*damping+dt*dt*spring));
    *drift=add(*drift,mul(*rate,dt));
    float size=root(dot(*drift,*drift));
    if(size>.012f){
        *drift=mul(*drift,.012f/size);
        Vec n=unit(*drift);
        *rate=sub(*rate,mul(n,clamp(dot(*rate,n),0,100)));
    }
}

// Backward Euler keeps a sudden change of attachment velocity bounded
// even at impact. Increasing normal load stiffens the local tissue.
static void oscillate(Vec *p,Vec *v,Vec target,Vec impulse,float k,float damping,float dt,float radius){
    Vec force=mul(sub(target,*p),dt*k);
    *v=mul(add(add(*v,impulse),force),1/(1+dt*damping+dt*dt*k));
    *p=add(*p,mul(*v,dt));
    float length=root(dot(*p,*p));
    if(length>radius){
        Vec normal=mul(*p,1/length);
        *p=mul(normal,radius);
        *v=sub(*v,mul(normal,clamp(dot(*v,normal),0,100)));
    }
}
void moveTissue(TissueLag *q,Vec deltaV,float tension,float contact,float dt){
    float tone=clamp(tension,0,1),press=clamp(contact,0,1);
    float stiff=1+.75f*tone+1.7f*press;
    float drag=1+.29f*tone+1.3f*press;
    oscillate(&q->deep,&q->velocity,vec(0,0,0),mul(deltaV,-.14f),
        1540*stiff,38*drag,dt,.006f);
    oscillate(&q->skin,&q->rate,q->deep,mul(deltaV,-.19f),
        845*stiff,26*drag,dt,.009f);
}
void offsetLayers(FibreBand *bands,const TissueLag *lag,float weight){
    for(int i=0;i<FIBRE_REGIONS;i++){
        const TissueLag *q=lag+i/2;
        FibreBand *b=bands+i;
        float scale=weight*(i==SOFT_THIGH?1.f:i==SOFT_FOREARM||i==SOFT_TRAP?.57f:.79f);
        Vec a=mul(q->deep,scale),s=mul(q->skin,scale);
        b->muscle.pull=add(b->muscle.pull,mul(a,.35f));
        b->fascia.pull=add(b->fascia.pull,a);
        b->fat.pull=add(b->fat.pull,mixV(a,s,.68f));
        b->skin.pull=add(b->skin.pull,s);
    }
}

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
