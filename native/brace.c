#include "brace.h"

static float ramp(float a,float b,float t){
    float u=clamp((t-a)/(b-a),0,1);
    return u*u*(3-2*u);
}
static float mass(const Brace *p,int i){
    return 72*p->width[i]*p->width[i]*p->height[i];
}
// Position plus velocity over the natural frequency of the inverted
// pendulum predicts where a foot must catch the travelling centre of mass.
// Select the landing mark only during swing, never move it after planting.
static void recovery(BraceState *q,const Brace *p,float t,float dt,int helper){
    float x=helper?q->back:q->travel*.68f;
    float v=helper?q->recoil:q->velocity*.68f;
    float edge=helper?.057f:.151f;
    float cp=x+v*root(.97f*p->height[helper]/9.81f);
    q->capture[helper]=cp;
    if(!q->liftOff[helper]){
        if(cp<=edge||(helper&&!q->first))return;
        q->liftOff[helper]=t+(helper?.043f:.06f);
        q->plant[helper]=q->liftOff[helper]+(helper?.31f:.41f);
        q->step[helper]=helper?.13f:.19f;
    }
    float remaining=q->plant[helper]-t;
    if(remaining<=0)return;
    float target=clamp(cp+(helper?.087f:.071f),helper?.13f:.19f,helper?.24f:.36f);
    float adjust=clamp(remaining*6,0,1)*clamp(dt*24,0,1);
    q->step[helper]+=adjust*(target-q->step[helper]);
}

// Four effective masses: one horizontal and one vertical per participant.
// Only foot/leg reactions and the initial stumble change net momentum.
// Apply one palm impulse to both bodies, with opposite signs on each axis.
static void transfer(BraceState *q,float a,float b,float j,float lift){
    q->velocity-=j/(a*.68f);q->recoil+=j/(b*.74f);
    q->down-=lift/(a*.53f);q->giveRate+=lift/(b*.59f);
    q->impulse+=j;q->liftImpulse+=lift;
}
static void advance(BraceState *q,const Brace *p,float t,float dt){
    float a=mass(p,0),b=mass(p,1);
    float onset=ramp(0,.142f,t);
    float stand=ramp(.78f,1.53f,t);
    float braking=q->plant[0]?ramp(q->plant[0]-.17f,q->plant[0]+.05f,t):0;
    q->reach=p->assist*ramp(.145f,.418f,t)*(1-ramp(1.38f,1.88f,t));
    float squeeze=q->travel-q->back-.158f;
    float closing=q->velocity-q->recoil;
    float spring=1470*(squeeze-q->indent-q->pad.palm)+90*closing;
    BOOL touching=q->reach==1&&squeeze>0;
    if(touching&&!q->first)q->first=t;
    float settle=ramp(q->first,q->first+.054f,t);
    q->normal=touching?settle*clamp(spring,0,3.65f*b):0;
    // Project relative descent onto the upper sleeve. The elbows follow
    // part of the fall rather than forcing the entire drop into the cloth.
    float slide=.72f*dt*(q->down-q->giveRate);
    q->friction=pressPad(&q->pad,q->normal,slide,dt,p->slick?.115f:.55f);
    q->indent=q->pad.skin+q->pad.deep;
    float restoring=braking*(25*(q->travel-.206f*(1-stand))+6.8f*q->velocity);
    float acceleration=39.6f*onset*(1-onset)+5.4f*q->travel-1.70f*q->velocity-restoring;
    float planted=q->plant[1]?ramp(q->plant[1]-.06f,q->plant[1]+.08f,t):0;
    q->velocity+=dt*acceleration;
    q->recoil-=dt*((29+17*planted)*q->back+(6.8f+3*planted)*q->recoil);
    q->down+=dt*((.58f*q->travel-q->drop)*59-11*q->down);
    q->giveRate-=dt*(49*q->give+10*q->giveRate);
    transfer(q,a,b,dt*q->normal,dt*q->friction);
    q->travel+=dt*q->velocity;q->back+=dt*q->recoil;
    q->drop+=dt*q->down;q->give+=dt*q->giveRate;
    recovery(q,p,t,dt,0);
    recovery(q,p,t,dt,1);
}
BraceState braceAt(const Brace *pair,float seconds){
    BraceState q={0};
    float t=clamp(seconds,0,BRACE_SECONDS)-.60f;
    // Reintegrate the short event from rest for deterministic seeking.
    // No shared mutable simulation state between export and the inspector.
    const float dt=1.f/240;
    for(int k=0;k*dt<t;k++)advance(&q,pair,k*dt,clamp(t-k*dt,0,dt));
    float end=1-ramp(2.35f,3.15f,t);
    q.travel*=end;q.drop*=end;q.back*=end;q.give*=end;q.time=t;
    return q;
}
void bracePosture(BodyMotion *m,const BraceState *s,const Brace *p,int helper){
    float t=s->time;
    float engage=helper?s->reach:clamp(s->travel*3.6f,0,1);
    float stress=clamp(s->normal/150,0,1);
    float shift=helper?-s->back:s->travel;
    float squat=helper?.064f*engage+s->give+.48f*s->back:s->drop;
    if(helper){
        // Lower a taller helper at the hips, keeping the palms within
        // the arm span even as the supported knees flex after contact.
        float mismatch=(p->height[1]-p->height[0])/p->height[1];
        squat+=engage*clamp(.068f+1.26f*mismatch,-.051f,.26f);
        shift+=.031f*engage;
    }
    m->lean=helper?.14f*engage-.76f*s->back:1.36f*shift;
    m->center.y=shift-.419f*m->lean/root(1+m->lean*m->lean);
    m->center.z-=squat;
    m->effort=clamp(.68f*engage+.32f*stress,0,1);
    m->bank=(helper?-.044f:.086f)*engage;
    if(!s->liftOff[helper])return;
    int foot=helper?0:1;
    float start=s->liftOff[helper],land=s->plant[helper];
    float lift=ramp(start,land,t),home=ramp(helper?1.60f:1.85f,helper?2.12f:2.43f,t);
    float u=lift-home;
    LegPose *leg=&m->leg[foot];
    leg->flight=4*u*(1-u);
    leg->sole.y+=(helper?-1:1)*s->step[helper]*u;
    leg->sole.x+=(helper?-1:1)*.046f*u;
    leg->sole.z=.083f*leg->flight;
    m->center.x+=(helper?1:-1)*(.041f*leg->flight-.026f*u);
    m->center.z-=.017f*leg->flight;
    BOOL swing=(lift>0&&lift<1)||(home>0&&home<1);
    float share=clamp(s->capture[helper]/s->step[helper],0,1);
    m->rightSupport=.5f+(helper?1:-1)*(swing?.5f:-.33f*share*u);
    m->pressure=mixV(m->leg[0].sole,m->leg[1].sole,m->rightSupport);
}

BOOL braceDynamicsTests(void){
    if(!responseTests())return FALSE;
    BraceState momentum={0};
    transfer(&momentum,76,57,7.1f,2.5f);
    float x=momentum.velocity*76*.68f+momentum.recoil*57*.74f;
    float y=momentum.down*76*.53f+momentum.giveRate*57*.59f;
    if(x*x+y*y>1e-10f||momentum.recoil<=0||momentum.down>=0)return FALSE;
    Brace pair={{1,.95f},{1,.91f},1},solo=pair;solo.assist=0;
    Brace satin=pair;satin.slick=1;
    float peak=0,unassisted=0,helped=0;
    float travel=0,slick=0,normalWork=0,step=0;
    BOOL reversed=FALSE;
    for(int i=0;i<=240;i++){
        float t=i/60.f;
        BraceState a=braceAt(&pair,t),b=braceAt(&solo,t);
        BraceState c=braceAt(&satin,t);
        if(c.friction>c.normal*.115f+.0001f||c.friction<-c.normal*.115f-.0001f)return FALSE;
        if(c.normal!=a.normal||c.travel!=a.travel||a.pad.distance<travel||
            c.pad.distance<slick||a.pad.work<normalWork)return FALSE;
        if(a.friction<0)reversed=TRUE;
        if(a.plant[1]&&a.time>=a.plant[1]){
            if(step&&step!=a.step[1])return FALSE;
            step=a.step[1];
        }
        if(a.first&&a.liftOff[1]&&a.liftOff[1]<=a.first)return FALSE;
        if(i==96&&!(c.drop>a.drop+.006f&&a.give>c.give+.01f))return FALSE;
        travel=a.pad.distance;slick=c.pad.distance;normalWork=a.pad.work;
        if(b.normal||b.friction||b.back||b.indent||b.first||b.reach)return FALSE;
        if(!a.first&&a.travel!=b.travel)return FALSE;
        if(a.normal<0||a.friction<-.55f*a.normal-.0001f||a.friction>.55f*a.normal+.0001f||
           (a.normal&&(a.reach<1||a.indent<=0||a.first<.41f)))return FALSE;
        if(a.normal>peak)peak=a.normal;
        if(a.travel>helped)helped=a.travel;
        if(b.travel>unassisted)unassisted=b.travel;
        if(i==240&&(a.travel||a.back||a.normal||a.reach||a.drop||b.travel))return FALSE;
    }
    WCHAR msg[160];
    wsprintfW(msg,L"Balance peak %d assisted %d unassisted %d mm\r\n",(int)peak,(int)(helped*1000),(int)(unassisted*1000));
    logLine(msg);
    if(!reversed||!step||!(travel>.02f&&slick>travel+.018f&&normalWork>0))return FALSE;
    return peak>100&&peak<180&&helped+.035f<unassisted;
}
