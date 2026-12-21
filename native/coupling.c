#include "cargo.h"
#include "haul.h"

static float step(float t,float a,float b){
    float u=clamp((t-a)/(b-a),0,1);
    return u*u*u*(10+u*(6*u-15));
}
int haulSteps(const Beat *b,const Route *r){
    return maxI(1,(int)(haulLength(b,r)/.255f+.9999f));
}
// Short acceleration and braking intervals keep the stride frequency
// nearly constant even on a long detour.
float haulProgress(const Route *r,float phase){
    float t=phase*r->carry.seconds-2.5f,d=r->carry.seconds-5;
    if(t<=0||d<=0)return 0;
    if(t>=d)return 1;
    float a=clamp(.25f*d,.01f,.36f);
    if(t<a)return .5f*t*t/(a*(d-a));
    if(t>d-a)return 1-.5f*(d-t)*(d-t)/(a*(d-a));
    return (t-.5f*a)/(d-a);
}
Pose carrierAt(const Beat *b,const Route *r,float phase){
    return haulPath(b,r,haulProgress(r,phase));
}
// A unilateral table contact supplies only the part of the weight the
// arms have not taken. Integrate from pickup on every seek. The controller
// can briefly exceed the sustained rating once a lift test succeeds.
static float vertical(LoadPose *p,float rating){
    const float g=9.81f,dt=1.f/120;
    float x=0,v=0,t=p->phase*p->seconds;
    float limit=rating*g*(p->mass<=rating?1.16f:1);
    for(int i=144;i*dt<t;i++){
        float time=i*dt,left=p->seconds-time,h=clamp(t-time,0,dt);
        float take=step(time,1.21f,1.55f)*step(left,1.23f,1.58f);
        float target=.215f*step(time,1.55f,2.22f)*step(left,1.70f,2.42f);
        float drive=g+520*(target-x)-40*v;
        p->force=take*clamp(p->mass*drive,0,limit);
        v+=h*(p->force/p->mass-g);
        x+=h*v;
        if(x<=0){x=0;v=0;}
        if(time>2.85f&&left>2.8f){
            // Skip only the settled part of a long hold.
            x=p->mass<=rating?.215f:0;v=0;
            p->force=clamp(p->mass*g,0,limit);
            i=maxI(i,(int)((p->seconds-2.8f)*120)-1);
        }
    }
    return x;
}
// Horizontal spring and damper between the moving handles and the
// intended grip. Both the actor and the independent prop sample this
// response. A bounded recent history makes reverse playback deterministic.
static Vec inertia(const Beat *b,const Route *r,LoadPose *p){
    float t=p->seconds*p->phase;
    if(t<=2.5f||t>=p->seconds-2.06f)return vec(0,0,0);
    const float dt=1.f/90;
    float k=clamp(6200/p->mass,310,900),d=1.68f*root(k);
    Vec last=carrierAt(b,r,(t-40*dt)/p->seconds).position;
    Vec lag={0},speed={0},acc={0};
    for(int i=39;i>=0;i--){
        Vec target=carrierAt(b,r,(t-i*dt)/p->seconds).position;
        Vec change=sub(target,last);
        Vec relative=sub(speed,mul(change,1/dt));
        acc=mul(add(mul(lag,k),mul(relative,d)),-1);
        speed=add(speed,mul(acc,dt));
        lag=add(lag,sub(mul(speed,dt),change));
        last=target;
    }
    p->reaction=turn(mul(acc,-p->mass),-b->from.angle);
    float length=root(dot(lag,lag));
    return turn(mul(lag,length>.014f?.014f/length:1),-b->from.angle);
}
LoadPose haulLoad(const Beat *b,const Route *r,float phase){
    LoadPose p={0};
    p.haul=b;p.track=r;p.kind=LIFT_CRATE;p.mass=r->carry.mass;
    p.seconds=r->carry.seconds;p.phase=clamp(phase,0,1);
    float t=p.phase*p.seconds,left=p.seconds-t;
    float cap=r->carry.capacity;
    p.reach=step(t,.11f,1.01f)*step(left,.10f,1.02f);
    p.grip=step(t,1.01f,1.21f)*step(left,1.02f,1.22f);
    float dz=vertical(&p,cap);
    p.lift=clamp(dz/.215f,0,1);
    p.prop=add(vec(0,.55f-.18f*p.lift,.8f+dz),inertia(b,r,&p));
    p.reaction.z=-p.force;
    float strain=root(dot(p.reaction,p.reaction))/(cap*9.81f);
    p.effort=clamp(.12f*p.grip+.88f*strain,0,1);
    p.compression=clamp(p.force/8200,0,.026f);
    float bend=step(t,.03f,.93f)*step(left,.03f,.94f);
    float shake=p.mass>cap?.017f*sine(31*t)*p.effort:0;
    float tall=clamp((r->carry.height-.83f)/.31f,0,1);
    p.squat=clamp((.47f+.41f*tall)*bend+.185f*p.effort+shake-
                  (.42f+.32f*tall)*p.lift,0,1);
    p.lean=(.48f+.19f*tall)*bend-(.41f+.17f*tall)*p.lift+shake;
    p.focus=step(t,0,.57f)*step(left,0,.72f)*(1-.72f*p.lift);
    return p;
}
LoadPose actionLoad(const Beat *b,const Route *r,int frame,int fps){
    if(!b||b->action!=HAUL)return beatLoad(b,frame,fps);
    if(!r||frame<b->first||frame>b->last||b->last<=b->first)return (LoadPose){0};
    return haulLoad(b,r,(float)(frame-b->first)/(b->last-b->first));
}
