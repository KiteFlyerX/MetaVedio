#include "skid.h"
#include "cargo.h"
#include "haul.h"
#include "slip.h"

static float step(float t,float a,float b){
    float u=clamp((t-a)/(b-a),0,1);
    return clamp(u*u*u*(10+u*(6*u-15)),0,1);
}
int haulSteps(const Beat *b,const Route *r){
    int count=maxI(1,(int)(haulLength(b,r)/.255f+.9999f));
    return r->cushion?count+(count&1):count;
}
// Short acceleration and braking intervals keep the stride frequency
// nearly constant even on a long detour.
static float travel(float t,float d){
    if(t<=0||d<=0)return 0;
    if(t>=d)return 1;
    float a=clamp(.25f*d,.01f,.36f);
    if(t<a)return .5f*t*t/(a*(d-a));
    if(t>d-a)return 1-.5f*(d-t)*(d-t)/(a*(d-a));
    return (t-.5f*a)/(d-a);
}
float haulProgress(const Route *r,float phase){
    float t=phase*r->carry.seconds;
    if(!r->cushion)return travel(t-2.5f,r->carry.seconds-5);
    float stop=testStart(r),walk=stop-2.5f;
    if(t<=stop)return .5f*travel(t-2.5f,walk);
    if(dropped(r)&&!skidding(r))return .5f;
    return .5f+.5f*travel(t-stop-pauseLength(r),walk);
}
Pose carrierAt(const Beat *b,const Route *r,float phase){
    Pose a=haulPath(b,r,haulProgress(r,phase));
    if(dropped(r)&&!skidding(r)){
        float t=clamp((looseAge(r,phase)-.075f)/.76f,0,1);
        a.position=add(a.position,turn(vec(0,-.38f*t*t*(3-2*t),0),a.angle));
    }
    return a;
}
// The centre of mass is lowest when both soles are down. Some of this
// displacement travels through the elbows into the suspended box.
static float dip(const Route *r,int pairs,float time){
    if(time<=2.5f||time>=r->carry.seconds-2.5f)return 0;
    float s=2*pairs*haulProgress(r,time/r->carry.seconds);
    float u=s-(int)s;
    float arc=4*u*(1-u);
    float stop=r->cushion?step(s>pairs?s-pairs:pairs-s,0,1):1;
    return stop*step(s,0,1)*step(2*pairs-s,0,1)*(1-arc*arc);
}
// A unilateral table contact supplies only the part of the weight the
// arms have not taken. Integrate from pickup on every seek. The controller
// can briefly exceed the sustained rating once a lift test succeeds.
static float vertical(LoadPose *p,float rating,int pairs){
    const float g=9.81f,dt=1.f/120;
    float x=0,v=0,t=p->phase*p->seconds;
    BOOL overload=p->mass>rating;
    float limit=rating*g*(overload?1:1.16f);
    for(int i=144;i*dt<t;i++){
        float time=i*dt,left=p->seconds-time,h=clamp(t-time,0,dt);
        float take=step(time,1.21f,1.55f)*step(left,1.23f,1.58f);
        float target=.215f*step(time,1.55f,2.22f)*step(left,1.70f,2.42f)
            -.008f*dip(p->track,pairs,time);
        // A stalled lift loses purchase as the character tires. Keep
        // the downward support residual on the table until release.
        if(overload)take*=1-step(time,1.67f,3.12f)*(.12f+.04f*sine(16*time));
        float drive=g+520*(target-x)-40*v;
        p->force=take*clamp(p->mass*drive,0,limit);
        v+=h*(p->force/p->mass-g);
        x+=h*v;
        if(x<=0){x=0;v=0;}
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
// Move the leading foot first, leaving the supporting shoe fixed in
// world space. Both the leg solver and the tissue history use this phase.
static void feet(LoadPose *p,int pairs){
    const Beat *b=p->haul;const Route *r=p->track;
    float u=haulProgress(r,p->phase),s=pairs*u;
    if(s<=0||s>=pairs)return;
    int i=(int)s;
    Vec a=haulPath(b,r,(float)i/pairs).position;
    Vec end=haulPath(b,r,(float)(i+1)/pairs).position;
    Vec center=haulPath(b,r,u).position;
    Vec v=turn(sub(end,a),-b->from.angle);
    int lead=(v.x*v.x>.018f*.018f?v.x:v.y)>0;
    for(int j=0;j<2;j++){
        float t=clamp(2*(s-i)-(j!=lead),0,1);
        Vec anchor=mixV(a,end,t*t*(3-2*t));
        p->footShift[j]=turn(sub(anchor,center),-b->from.angle);
        float arc=4*t*(1-t);
        p->stance+=(j?-1:1)*arc*arc;
    }
}
LoadPose haulLoad(const Beat *b,const Route *r,float phase){
    LoadPose p={0};
    p.haul=b;p.track=r;p.kind=LIFT_CRATE;p.mass=r->carry.mass;
    p.seconds=r->carry.seconds;p.phase=clamp(phase,0,1);
    float t=p.phase*p.seconds,left=p.seconds-t;
    float cap=r->carry.capacity;
    p.reach=step(t,.11f,1.01f)*step(left,.10f,1.02f);
    p.grip=step(t,1.01f,1.21f)*step(left,1.02f,1.22f);
    int pairs=haulSteps(b,r);
    float dz=vertical(&p,cap,pairs);
    p.lift=step(dz,0,.201f);
    p.prop=add(vec(0,.55f-.18f*p.lift,.8f+dz),inertia(b,r,&p));
    p.reaction.z=-p.force;
    float strain=root(dot(p.reaction,p.reaction))/(cap*9.81f);
    p.effort=clamp(.12f*p.grip+.88f*strain,0,1);
    p.compression=clamp(p.force/8200,0,.026f);
    float bend=step(t,.03f,.93f)*step(left,.03f,.94f);
    float shake=p.mass>cap?.017f*sine(31*t)*p.effort:0;
    float tall=clamp((r->carry.height-.83f)/.31f,0,1);
    p.squat=clamp((.47f+.41f*tall)*bend+.185f*p.effort+shake+.098f*dip(r,pairs,t)-
                  (.42f+.32f*tall)*p.lift,0,1);
    p.lean=(.48f+.19f*tall)*bend-(.41f+.17f*tall)*p.lift+shake;
    p.focus=step(t,0,.57f)*step(left,0,.72f)*(1-.72f*p.lift);
    feet(&p,pairs);
    if(skidding(r))skidLoad(&p);
    else if(r->cushion)stumble(&p);
    return p;
}
LoadPose actionLoad(const Beat *b,const Route *r,int frame,int fps){
    if(!b||b->action!=HAUL)return beatLoad(b,frame,fps);
    if(!r||frame<b->first||frame>b->last||b->last<=b->first)return (LoadPose){0};
    return haulLoad(b,r,(float)(frame-b->first)/(b->last-b->first));
}
