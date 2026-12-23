#include "team.h"

// The contact solver uses metres along the side-step. The vertical rail
// solver supplies the normal load and receives the two knee deflections.
static float lengthOf(Vec v){return root(dot(v,v));}
static float ramp(float x,float a,float b){
    float u=clamp((x-a)/(b-a),0,1);
    return u*u*(3-2*u);
}
float soleTraction(const Project *p,Pose stand,float side,float width){
    // A shoe can straddle the edge. Sample heel, midsole and ball on both
    // sides, counting each contact only once even on overlapping patches.
    int wet=0;
    for(int i=0;i<p->count;i++){
        const Object *o=p->obj+i;
        if(o->type!=GROUND||!o->appearance||o->count)continue;
        Vec pos=turn(sub(stand.position,o->base.position),-o->base.angle);
        if(pos.z<-.01f||pos.z>.01f)continue;
        for(int j=0;j<6;j++){
            Vec foot=vec(side*.105f*width+(j%2?.034f:-.034f),side*.045f-.045f+.093f*(j/2),0);
            Vec d=add(pos,turn(foot,stand.angle-o->base.angle));
            if(4*d.x*d.x<=o->size.x*o->size.x&&4*d.y*d.y<=o->size.y*o->size.y)wet|=1<<j;
        }
    }
    int total=0;
    for(;wet;wet>>=1)total+=wet&1;
    return .72f-(.72f-.058f)*total/6;
}
void teamFooting(const Project *p,const Beat *b,Route *r,BOOL protection){
    TeamLift *t=&r->team;
    memset(&t->crossing,0,sizeof t->crossing);
    Vec path=turn(sub(t->end,t->start),-b->from.angle);
    // Turning lifts have a different swept envelope and a rotating stance.
    if(t->alignment||path.y*path.y>.01f*path.x*path.x)return;
    int n=teamStrides(t);
    float walk=teamDuration(t,p->fps)-TEAM_START-TEAM_FINISH;
    float width[2],side[2];
    Pose origin[2];
    for(int i=0;i<2;i++){
        origin[i]=teamActor(b,r,i?t->peer:b->actor,0);
        side[i]=(path.x>0)!=i?1.f:-1.f;
        int actor=findObject(p,i?t->peer:b->actor);
        int build=p->profiles[actor].shape.build;
        width[i]=build?.0096f*build:p->obj[actor].appearance?.91f:1;
    }
    for(int k=1;k<n;k++){
        float x=(float)k/n;
        float mu[2];
        for(int i=0;i<2;i++){
            Pose stand=origin[i];
            stand.position=add(stand.position,mul(sub(t->end,t->start),x));
            mu[i]=soleTraction(p,stand,side[i],width[i]);
        }
        if(mu[0]>=.70f&&mu[1]>=.70f)continue;
        // Invert the nominal quintic walk, preserving pre-contact velocity.
        float lo=0,hi=1;
        for(int a=0;a<22;a++){
            float u=(lo+hi)*.5f;
            if(u*u*u*(10+u*(6*u-15))<x)lo=u;
            else hi=u;
        }
        float v=30*hi*hi*(1-hi)*(1-hi)*lengthOf(path)/walk;
        // Partial contact may still supply enough friction for this load.
        BOOL holds=TRUE;
        for(int i=0;i<2;i++){
            float body=2.95f*t->capacity[i];
            if(11*v*body>mu[i]*9.81f*(body+.5f*t->mass))holds=FALSE;
        }
        if(holds)continue;
        for(int i=0;i<2;i++){
            Pose plant=origin[i];
            plant.position=add(plant.position,mul(sub(t->end,t->start),(float)(k+1)/n));
            t->crossing.plant[i]=soleTraction(p,plant,side[i],width[i]);
        }
        t->crossing.stride=k;
        t->crossing.friction[0]=mu[0];t->crossing.friction[1]=mu[1];
        t->crossing.speed=v;t->crossing.walk=walk;
        t->crossing.onset=TEAM_START+hi*walk;
        // The decision is causal. Only simulate through the braking phase.
        // Both outcomes share the exact same motion until after that point.
        // Reserve time for either actor during the forecast. Replace the
        // candidate mask with the actual contacts before scheduling.
        t->crossing.knees=protection?3:0;
        t->seconds=teamDuration(t,p->fps);
        TeamState q=teamSample(t,(t->crossing.onset+.34f)/t->seconds);
        t->crossing.lower=q.motion.lower;
        t->crossing.knees=q.motion.knees;
        return;
    }
}
void tandemStep(const TeamLift *t,TeamState *q,float time,float dt){
    float age=time-t->crossing.onset;
    if(age+dt<=0||age>=REBALANCE)return;
    Tandem *m=&q->motion;
    if(age<=0){
        dt+=age;age=0;
        m->speed=m->carrier[0].speed=m->carrier[1].speed=t->crossing.speed;
    }
    float step=lengthOf(sub(t->end,t->start))/teamStrides(t);
    float damping=clamp(30*root(t->mass),28,155);
    float reaction=0,beyond=0;
    for(int i=0;i<2;i++){
        Carrier *a=m->carrier+i;
        float mass=2.95f*t->capacity[i];
        // Evaluate BOTH rail forces against the same pre-step case state.
        float pull=1680*(m->box-a->travel)+damping*(m->speed-a->speed);
        a->pull=pull;reaction-=pull;
        float normal=mass*9.81f+q->force[i];
        float limit=t->crossing.friction[i]*normal;
        float balance=a->travel+.235f*a->speed+.027f*pull/mass;
        beyond+=clamp(balance-.111f,0,.12f);
        if(pull>0)a->impulse+=pull*dt;
        // The partner feels the load through the grip. A light
        // pull can be absorbed in place before taking a slower follow step.
        if(!a->step&&age>=.082f&&(a->slide>.018f||a->impulse>.13f*mass||age>=.34f))
            a->step=age+(a->slide>.018f?.04f:.075f);
        float transfer=a->step?ramp(age,a->step+.055f,a->step+.235f):0;
        float demand=mass*(47*(step*transfer-a->travel)-11*a->speed);
        // A long wet patch can also compromise the corrective foothold.
        float capacity=limit+transfer*(t->crossing.plant[i]*normal-limit);
        float friction=clamp(demand,-capacity,capacity);
        if(demand< -capacity&&a->speed>0&&(!a->step||age<a->step+.15f))
            a->slide+=dt*a->speed*(1+capacity/demand)*(1-transfer);
        a->speed+=(friction+pull)*dt/mass;
        a->travel+=dt*a->speed;
        float catchLoad=clamp(a->slide*1.17f+.0034f*a->impulse,0,.185f);
        float target=m->lower?catchLoad+.073f*ramp(age,.19f,.61f):catchLoad*(1-ramp(age,.49f,1.21f));
        a->dip+=(target-a->dip)*dt*12;
    }
    m->speed+=dt*reaction/t->mass;
    m->box+=dt*m->speed;
    // Combined extrapolated COM overrun, after allowing each actor a
    // support margin. A cautious pair can also stop on a measurable
    // slide of either sole, even if the partner could arrest the load.
    if(age>.14f&&age<.30f){
        BOOL sliding=m->carrier[0].slide>.045f||m->carrier[1].slide>.045f;
        if(beyond>.124f||(t->strategy==TEAM_CAUTIOUS&&sliding))m->lower=1;
        if(!t->crossing.knees)return;
        // Test the braking distance available at the next plant. A wet
        // first step alone is insufficient to trigger a knee contact.
        for(int i=0;i<2;i++){
            const Carrier *a=m->carrier+i;
            float room=step+.065f-a->travel;
            float mass=2.95f*t->capacity[i];
            float brake=t->crossing.plant[i]*(9.81f+q->force[i]/mass);
            if(a->slide>.055f&&a->speed>0&&a->speed*a->speed>2*brake*room){
                m->lower=1;m->knees|=1<<i;
            }
        }
    }
}
float tandemOffset(const TeamLift *t,const Tandem *q,float phase){
    float age=t->seconds*phase-t->crossing.onset;
    if(age<=0||age>=REBALANCE)return 0;
    float fraction=teamProgress(t,phase)-(float)t->crossing.stride/teamStrides(t);
    return (q->box/lengthOf(sub(t->end,t->start))-fraction)*(1-ramp(age,1.33f,REBALANCE));
}
void tandemPose(const TeamLift *t,const Tandem *q,LoadPose *p,Vec path){
    float age=p->phase*t->seconds-t->crossing.onset;
    int n=teamStrides(t);
    float length=lengthOf(path),step=length/n;
    Vec axis=mul(path,1/length);
    const Carrier *a=q->carrier+p->partner;
    float neutral=(teamProgress(t,p->phase)-(float)t->crossing.stride/n)*length;
    float fade=1-ramp(age,1.33f,REBALANCE);
    p->prop=add(p->prop,mul(path,tandemOffset(t,q,p->phase)));
    p->reaction=vec(axis.x*a->pull*fade,axis.y*a->pull*fade,-p->force);
    p->sway=(a->travel-neutral)*axis.x*fade;
    int lead=axis.x>0;
    for(int j=0;j<2;j++){
        // The leading shoe slips under load, then replants. The trailing
        // foot stays fixed in world space until weight is transferred.
        float delay=a->slide>0?.15f:0;
        float since=age-a->step-(j==lead?delay:.42f);
        float u=a->step?ramp(since,0,j==lead&&delay?.218f:.282f):0;
        float travel=(j==lead?a->slide:0)*(1-u)+step*u;
        p->footShift[j]=mul(axis,travel-neutral);
        p->stance+=(j?-1:1)*4*u*(1-u);
    }
    float strain=clamp(a->dip*5.3f,0,1)*fade;
    float alert=clamp(a->slide*10+a->impulse*.05f,0,1)*(1-ramp(age,.44f,1.29f));
    p->alarm=alert;
    // The sliding hip leads its rib cage. At the other rail the pull
    // draws the shoulders forward before the planted foot can follow.
    p->brace=clamp(axis.x*(.043f*strain-.112f*alert*clamp(a->slide/.096f,0,1))+
        .00148f*p->reaction.x,-.188f,.188f);
    p->focus=clamp(p->focus+.65f*alert,0,1);
    p->effort=clamp(p->effort+.24f*alert,0,1);
    p->gripBias=clamp(p->reaction.x*.064f,-7.f,7.f);
    p->squat+=.088f*strain;
    p->lean+=.105f*strain;
}

// Once the case is supported, the remaining forces are those on the
// actors. Solve hand support once in the same sign convention on both
// sides. The knee and palm pads have finite compressive travel.
void protectionLoad(const TeamLift *t,const TeamState *state,LoadPose *p,Vec path){
    Protection *g=&p->protect;
    int i=p->partner,mask=t->crossing.knees;
    float age=p->phase*t->seconds-state->motion.settled;
    float body=2.95f*t->capacity[i]*9.81f;
    g->age=age;g->side=path.x>0?1:-1;
    g->down=(mask>>i)&1;
    BOOL link=teamAssisted(t);
    g->helper=link&&!g->down;
    // The palm remains on the rail while fingers uncurl. Both actors
    // wait for an actual floor reaction, including on a reverse seek.
    p->grip*=1-ramp(age,0,.145f);
    float transfer=0;
    if(link){
        int subject=mask==1?0:1;
        float available=9.81f*t->capacity[1-subject]*.52f;
        float wanted=2.95f*t->capacity[subject]*9.81f*.18f;
        transfer=clamp(wanted,0,available);
        g->join=ramp(age,.61f,1.11f)*(1-ramp(age,2.19f,2.81f));
        float load=transfer*ramp(age,1.11f,1.41f)*(1-ramp(age,1.82f,2.19f));
        g->shared=g->helper?-load:load;
    }
    // Assistance reduces the time spent on the injured side. Ground
    // reactions taper before a support can lift, never during free flight.
    float rise=2.23f-.46f*clamp(transfer/(.18f*body),0,1);
    if(g->down){
        g->kneel=ramp(age,.065f,.625f)*(1-ramp(age,rise,rise+.62f));
        g->plant=ramp(age,.155f,.70f)*(1-ramp(age,rise-.14f,rise+.39f));
        float knee=ramp(age,.625f,.741f)*(1-ramp(age,rise-.21f,rise));
        float palm=ramp(age,.70f,.815f)*(1-ramp(age,rise-.37f,rise-.14f));
        float impact=clamp(state->motion.carrier[i].slide*1.75f,0,.27f);
        g->kneeForce=knee*(body*(.32f+impact*(1-ramp(age,.74f,1.02f)))-.36f*g->shared);
        g->palmForce=palm*clamp(.17f*body-.62f*g->shared,0,180);
        p->brace=g->side*(.112f*g->kneel+.035f*g->palmForce/180);
        p->lean+=.78f*g->kneel;
    }
    g->feet=body-g->palmForce-g->kneeForce-g->shared;
    p->alarm=clamp(g->kneel+.54f*g->join,0,1)*(1-ramp(age,.67f,1.55f));
    p->focus=clamp(p->focus-.48f*g->join,0,1);
    p->effort=clamp(p->effort+.35f*g->kneel+root(g->shared*g->shared)/235,0,1);
}
