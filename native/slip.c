#include "skid.h"
#include "slip.h"
#include "haul.h"

static float ease(float t){t=clamp(t,0,1);return t*t*(3-2*t);}
static const float gravity=9.81f;
// The left handle is the temporary pivot. A film of moisture reduces
// static friction under the right palm during the mid-carry regrip.
// Sliding lowers it further. Squeeze follows sensed motion after a delay.
GripTest testHold(const Route *r,float seconds){
    GripTest q={0};
    float m=r->carry.mass,need=.5f*m*gravity,delay=0;
    const float dt=1.f/240;
    q.right=need;
    for(int i=0;i<360&&i*dt<seconds;i++){
        float t=i*dt,h=clamp(seconds-t,0,dt);
        float mu=.72f+((q.tilt>0?.268f:.294f)-.72f)*ease((t-.12f)/.32f);
        q.press=ease((delay-.115f)/.12f);
        float limit=mu*.84f*r->carry.capacity*gravity*(1+.53f*q.press);
        if(q.tilt<=0&&limit>=need){q.right=need;continue;}
        delay+=h;q.right=limit;
        // Parallel-axis inertia about the supported handle. Positive
        // rotation lowers the box on the side with insufficient grip.
        float torque=(need-limit)*.586f*cosine(q.tilt);
        q.alpha=torque/(m*.112f)-7*q.spin;
        q.spin+=h*q.alpha;
        q.tilt+=h*q.spin;
        if(q.tilt>q.peak)q.peak=q.tilt;
        if(q.tilt<=0){q.tilt=0;q.spin=0;q.right=need;}
        if(q.tilt>=.152f){q.release=t+h;break;}
    }
    return q;
}
float gripResult(const Route *r,BOOL wet){
    if(!wet||r->carry.mass>r->carry.capacity)return 0;
    GripTest q=testHold(r,1.5f);
    return q.release>0?1+q.release:q.peak>0?1:0;
}
static Solid crateShape(const Route *r){
    // Lower steel corners, upper edges and the two projecting handles.
    static const Vec rim[]={
        {-.231f,0,-.1225f},{.231f,0,-.1225f},{-.231f,0,.1225f},{.231f,0,.1225f},
        {-.365f,0,.011f},{.365f,0,.011f},{-.365f,0,.04f},{.365f,0,.04f}};
    float m=r->carry.mass;
    return (Solid){rim,COUNT(rim),m,.024f*m,.38f,.15f};
}
static Vec handlePivot(void){return vec(-.293f,.37f,1.163f);}
Vec crateBase(const BodyState *b){
    return add(b->center,tip(vec(0,0,-.1225f),b->tilt));
}
float bottomGap(const Route *r,const BodyState *b){
    Solid s=crateShape(r);
    return solidBottom(b,&s);
}
// Replay only from separation; neither rendering history nor cache order
// is part of physics. Carry angular momentum through the release.
BodyState tumble(const Route *r,float freeSeconds){
    GripTest q=testHold(r,1.5f);
    Vec arm=tip(vec(.293f,0,-.0255f),q.tilt);
    BodyState b={add(handlePivot(),arm),vec(q.spin*arm.z,0,-q.spin*arm.x),q.tilt,q.spin};
    Solid s=crateShape(r);
    const float dt=1.f/240;
    for(int i=0;i<864&&!b.sleeping&&i*dt<freeSeconds;i++)
        advanceSolid(&b,&s,0,clamp(freeSeconds-i*dt,0,dt));
    return b;
}
BOOL landingSpan(const Route *r,float *minimum,float *maximum){
    BodyState b=tumble(r,0);
    Solid s=crateShape(r);
    float lo=0,hi=0;
    int steps=(int)((3.6f-(r->cushion-1))*240);
    for(int i=0;i<steps;i++){
        advanceSolid(&b,&s,0,1.f/240);
        for(int j=0;j<s.count;j++){
            float x=b.center.x+tip(s.rim[j],b.tilt).x;
            if(x<lo)lo=x;
            if(x>hi)hi=x;
        }
        if(b.sleeping)break;
    }
    *minimum=lo;*maximum=hi;
    return b.sleeping&&b.tilt==0;
}
float crateTilt(const Project *p,int id,int frame){
    const Beat *b=speakingAt(p,frame);
    if(!b||b->action!=HAUL||b->target!=id)return 0;
    const Route *r=p->routes+(b-p->drama.beats);
    if(!r->cushion)return 0;
    float phase=(float)(frame-b->first)/(b->last-b->first);
    if(skidding(r))return looseAge(r,phase)>=0?0:skidAt(r,skidTime(r,phase)).tilt;
    float freeTime=looseAge(r,phase);
    return freeTime>=0?tumble(r,freeTime).tilt:testHold(r,slipAge(r,phase)).tilt;
}
// Unload the arms, allow a short reflexive recoil and move each support
// shoe separately. Hands follow their own targets once the box is free.
void stumble(LoadPose *p){
    const Route *r=p->track;
    float age=slipAge(r,p->phase);
    if(age<=0)return;
    GripTest q=testHold(r,age);
    float off=looseAge(r,p->phase);
    if(!q.tilt&&off<0)return;
    p->tilt=q.tilt;
    p->slip=clamp(q.tilt/.152f,0,1);
    Vec v=vec(.293f,0,-.148f);
    p->prop=add(handlePivot(),tip(v,q.tilt));
    // Tangential and centripetal acceleration of the mass centre around
    // the remaining grip change the reaction before the fingers let go.
    Vec arm=tip(vec(.293f,0,-.0255f),q.tilt);
    p->force=p->mass*clamp(gravity-q.alpha*arm.x-q.spin*q.spin*arm.z,0,2*gravity);
    p->reaction=vec(p->mass*(q.spin*q.spin*arm.x-q.alpha*arm.z),0,-p->force);
    p->compression=clamp(p->force/8200,0,.026f);
    p->gripBias=q.right-.5f*p->force;
    p->effort=clamp(p->effort+.16f*q.press,0,1);
    p->squat+=.18f*p->slip;
    p->lean+=.12f*p->slip;
    p->twist+=.105f*p->slip;
    p->focus+=.6f*p->slip;
    if(off<0)return;
    float shock=ease(off/.12f)*(1-ease((off-.12f)/.5f));
    float back=ease((off-.075f)/.76f);
    p->force=p->gripBias=p->compression=0;p->reaction=vec(0,0,0);
    p->grip=1-ease(off/.09f);
    p->reach=1-ease((off-.12f)/1.03f);
    p->lift=1-ease(off/.60f);
    p->effort*=1-ease(off/.73f);
    p->twist*=1-back;
    p->squat=p->squat*(1-back)+.17f*shock;
    p->lean=p->lean*(1-back)-.25f*shock;
    p->focus=.92f;
    p->recoil=shock;
    p->stance=0;
    for(int j=0;j<2;j++){
        float t=clamp(2*(off-.075f)/.76f-j,0,1);
        float arc=4*t*(1-t);
        p->stance+=(j?-1:1)*arc*arc;
        p->footShift[j]=vec(0,.38f*(back-ease(t)),0);
    }
}
BOOL slipTests(void){
    Route r={0};r.carry.capacity=25;r.carry.mass=14;
    if(gripResult(&r,FALSE)||gripResult(&r,TRUE)!=1||testHold(&r,1.5f).tilt)return FALSE;
    r.carry.mass=20;
    float code=gripResult(&r,TRUE);
    if(code<=1||gripResult(&r,FALSE))return FALSE;
    BodyState previous=tumble(&r,0);
    int hit=0;
    for(int j=1;j<=60;j++){
        BodyState b=tumble(&r,j/30.f);
        if(bottomGap(&r,&b)<-.00001f)return FALSE;
        if(!hit&&b.velocity.z>previous.velocity.z+.1f)hit=j;
        if(j==6&&b.center.z>=previous.center.z)return FALSE;
        previous=b;
    }
    if(hit<10||hit>15||!previous.sleeping||previous.tilt!=0)return FALSE;
    r.carry.mass=34;
    return gripResult(&r,TRUE)==0;
}
