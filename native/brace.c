#include "brace.h"

static float ramp(float a,float b,float t){
    float u=clamp((t-a)/(b-a),0,1);
    return u*u*(3-2*u);
}
static float mass(const Brace *p,int i){
    return 72*p->width[i]*p->width[i]*p->height[i];
}
// Reduced sagittal model. A brief acceleration tips the trunk forward.
// The recovery leg starts braking only after the foot has swung forward.
// Palm pressure resists closing, never pulls a departing partner. Friction
// can unload the knees only within the force budget of the two palms.
static void advance(BraceState *q,const Brace *p,float t,float dt){
    float a=mass(p,0),b=mass(p,1);
    float onset=ramp(0,.142f,t);
    float braking=ramp(.39f,.61f,t),stand=ramp(.78f,1.53f,t);
    q->reach=p->assist*ramp(.145f,.418f,t)*(1-ramp(1.38f,1.88f,t));
    float squeeze=q->travel-q->back-.158f;
    float closing=q->velocity-q->recoil;
    float spring=1470*squeeze+90*closing;
    BOOL touching=q->reach==1&&squeeze>0;
    if(touching&&!q->first)q->first=t;
    float settle=ramp(q->first,q->first+.054f,t);
    q->normal=touching?settle*clamp(spring,0,3.65f*b):0;
    q->friction=clamp(770*q->drop+65*q->down,0,.55f*q->normal);
    q->indent=clamp(q->normal/15900,0,.011f);
    float restoring=braking*(25*(q->travel-.206f*(1-stand))+6.8f*q->velocity);
    float acceleration=39.6f*onset*(1-onset)+5.4f*q->travel-1.70f*q->velocity-restoring;
    // Both axes use equal and opposite hand forces. The legs supply
    // external restoring forces relative to their own planted feet.
    q->velocity+=dt*(acceleration-q->normal/(a*.68f));
    q->recoil+=dt*(q->normal/(b*.74f)-37*q->back-8*q->recoil);
    q->down+=dt*((.58f*q->travel-q->drop)*59-11*q->down-q->friction/(a*.53f));
    q->travel+=dt*q->velocity;q->back+=dt*q->recoil;q->drop+=dt*q->down;
    if(t<.575f)q->step[0]=clamp(.108f+.76f*q->travel,.11f,.36f);
    if(q->first&&t<q->first+.33f)q->step[1]=clamp(.135f+1.38f*q->back,.13f,.24f);
}
BraceState braceAt(const Brace *pair,float seconds){
    BraceState q={0};
    float t=clamp(seconds,0,BRACE_SECONDS)-.60f;
    // Reintegrate the short event from rest for deterministic seeking.
    // No shared mutable simulation state between export and the inspector.
    const float dt=1.f/240;
    for(int k=0;k*dt<t;k++)advance(&q,pair,k*dt,clamp(t-k*dt,0,dt));
    float end=1-ramp(2.35f,3.15f,t);
    q.travel*=end;q.drop*=end;q.back*=end;q.time=t;
    return q;
}
void bracePosture(BodyMotion *m,const BraceState *s,const Brace *p,int helper){
    float t=s->time;
    float engage=helper?s->reach:clamp(s->travel*3.6f,0,1);
    float stress=clamp(s->normal/150,0,1);
    float shift=helper?-s->back:s->travel;
    float squat=helper?.064f*engage+.00052f*s->friction+.48f*s->back:s->drop;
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
    if(helper&&!s->first)return;
    int foot=helper?0:1;
    float start=helper?s->first+.045f:.155f;
    float land=helper?s->first+.36f:.59f;
    float lift=ramp(start,land,t),home=ramp(helper?1.60f:1.85f,helper?2.12f:2.43f,t);
    float u=lift-home;
    LegPose *leg=&m->leg[foot];
    leg->flight=4*u*(1-u);
    leg->sole.y+=(helper?-1:1)*s->step[helper]*u;
    leg->sole.x+=(helper?-1:1)*.046f*u;
    leg->sole.z=.083f*leg->flight;
    m->center.x+=(helper?1:-1)*(.041f*leg->flight-.026f*u);
    m->center.z-=.017f*leg->flight;
    m->rightSupport=.5f+(helper?1:-1)*(.5f*leg->flight-.22f*u*(1-leg->flight));
    m->pressure=mixV(m->leg[0].sole,m->leg[1].sole,m->rightSupport);
}

BOOL braceDynamicsTests(void){
    Brace pair={{1,.95f},{1,.91f},1},solo=pair;solo.assist=0;
    float peak=0,unassisted=0,helped=0;
    for(int i=0;i<=240;i++){
        float t=i/60.f;
        BraceState a=braceAt(&pair,t),b=braceAt(&solo,t);
        if(b.normal||b.friction||b.back||b.indent||b.first||b.reach)return FALSE;
        if(!a.first&&a.travel!=b.travel)return FALSE;
        if(a.normal<0||a.friction<0||a.friction>.55f*a.normal||
           (a.normal&&(a.reach<1||a.indent<=0||a.first<.41f)))return FALSE;
        if(a.normal>peak)peak=a.normal;
        if(a.travel>helped)helped=a.travel;
        if(b.travel>unassisted)unassisted=b.travel;
        if(i==240&&(a.travel||a.back||a.normal||a.reach||a.drop||b.travel))return FALSE;
    }
    return peak>100&&peak<180&&helped+.035f<unassisted;
}
