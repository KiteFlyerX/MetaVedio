#include "skid.h"

// A lateral transfer crosses a short low-traction patch under the
// leading shoe. Distances are measured from the middle of the aisle.
static float ease(float t,float a,float b){
    float u=clamp((t-a)/(b-a),0,1);
    return u*u*(3-2*u);
}
static Vec held(const Skid *s){
    return vec(.16f*s->tilt,.37f-.46f*s->arm.travel+.42f*s->deficit,1.015f-.88f*s->arm.drop);
}
static void letGo(Skid *s,float t){
    s->release=t;
    s->launch=held(s);
    Flight *q=&s->box;
    q->x=tip(vec(1,0,0),s->tilt);
    q->y=vec(0,1,0);q->z=cross(q->x,q->y);
    q->center=add(s->launch,mul(q->z,.1225f));
    // The release impulse pushes away from the shins. Unequal hand
    // velocities give the freed case a small twist about all three axes.
    q->spin=vec(-.32f*s->arm.down-.14f,s->spin+.84f,.22f+2*s->deficit);
    q->velocity=add(vec(.035f,1.24f-.14f*s->arm.velocity,-.88f*s->arm.down),
        cross(q->spin,mul(q->z,.1225f)));
}
static void advance(Skid *s,const Route *r,float t,float dt){
    const Footing *f=&r->carry.skid;
    float kg=r->carry.mass,ratio=kg/r->carry.capacity;
    float load=s->release?0:ratio;
    BraceState *q=&s->arm;
    float friction=.65f+8.9f*ease(t,.17f,.39f);
    float drive=(8.65f+1.8f*ratio)*ease(t,0,.08f);
    s->slide=clamp(s->slide+dt*(drive*(1-ease(t,.10f,.18f))-friction),0,2);
    s->shoe+=dt*s->slide;

    // The spotter can take one quick step. A late arrival may reach out
    // but cannot transmit a force across a gap. A lighter partner yields.
    float weight=72*f->width*f->width*f->height;
    float distance=-f->offset.y;
    float lag=.14f+clamp((distance-.91f)*.34f,0,.42f);
    float arriving=lag+.265f;
    float reach=f->assist*ease(t,lag,arriving)*(1-ease(t,1.40f,1.81f));
    float stride=clamp(distance-.746f,0,.365f);
    float shortfall=clamp(distance-stride-.746f,0,3);
    s->stride=stride*reach;
    float squeeze=q->travel-q->back-.137f-shortfall;
    float spring=1600*squeeze+95*(q->velocity-q->recoil);
    BOOL inRange=shortfall<.001f;
    q->reach=reach*(inRange?1:.58f);
    q->normal=q->reach==1&&squeeze>0?ease(t,arriving,arriving+.05f)*clamp(spring,0,3*weight):0;
    if(q->normal&&!q->first)q->first=t;
    q->friction=clamp(580*q->drop+35*q->down,0,.48f*q->normal);
    q->indent=clamp(q->normal/15900,0,.011f);
    float brake=ease(t,.44f,.71f),recovery=ease(t,.94f,1.74f);
    float effort=brake*(27*(q->travel-(.165f+.044f*load)*(1-recovery))+6*q->velocity);
    float acc=.61f*drive*(1-ease(t,.13f,.24f))+4.2f*q->travel-1.78f*q->velocity-effort;
    q->velocity+=dt*(acc-q->normal/(48+kg*.65f));
    q->travel+=dt*q->velocity;
    q->recoil+=dt*(q->normal/(.7f*weight)-38*q->back-7.3f*q->recoil);
    q->back+=dt*q->recoil;
    q->down+=dt*(50*(.57f*q->travel-q->drop)-10*q->down-(q->friction+s->benchForce)/52);
    q->drop+=dt*q->down;
    if(t<.58f)s->step=clamp(.07f+.50f*q->travel,.07f,.245f);

    if(!s->release){
        // Integrate excess grip demand. A short overload is recoverable.
        // The right hand loses purchase earlier on a wet short handle.
        float demand=load*(1+.86f*q->travel+1.10f*q->drop+.14f*root(q->velocity*q->velocity)+
                           .57f*s->shoe*(1-recovery));
        float available=1.067f-.25f*f->wet+.0008f*q->normal+.0012f*q->friction;
        s->deficit=clamp(s->deficit+dt*clamp(demand-available,-.19f,2),0,.067f);
        s->spin+=dt*(35*s->deficit+1.1f*q->travel+1.1f*load*ease(t,0,.2f)*(1-recovery)
                     -30*s->tilt-6*s->spin);
        s->tilt+=dt*s->spin;
        if(s->deficit>=.067f)letGo(s,t+dt);
    }else{
        advanceFlight(&s->box,kg,dt);
        if(!q->first){
            float off=t-s->release;
            s->plant=ease(off,.26f,.80f)*(1-ease(off,1.36f,1.89f));
            s->benchForce=s->plant==1?ease(off,.80f,.92f)*(1-ease(off,1.21f,1.36f))*
                clamp(46+420*q->drop+32*q->down,0,112):0;
        }
    }
}
enum { RATE=240, SAMPLES=4*RATE };
static BOOL sameInput(const Route *a,const Route *b){
    const Footing *x=&a->carry.skid,*y=&b->carry.skid;
    return a->carry.mass==b->carry.mass&&a->carry.capacity==b->carry.capacity&&
        x->wet==y->wet&&x->assist==y->assist&&x->offset.y==y->offset.y&&x->height==y->height&&x->width==y->width;
}
Skid skidAt(const Route *r,float age){
    // A single short trace is shared by hands, fabric, body and camera.
    // Contention falls back to local replay, never to another take.
    static Skid trace[SAMPLES+1];
    static Route key;
    static LONG busy;
    static int through;
    float time=clamp(age,0,4);
    int n=(int)(time*RATE+.0001f);
    const float dt=1.f/RATE;
    Skid s={0};
    if(n&&InterlockedCompareExchange(&busy,1,0)==0){
        if(!sameInput(&key,r)){key=*r;through=0;}
        while(through<n){
            trace[through+1]=trace[through];
            advance(&trace[through+1],r,through*dt,dt);through++;
        }
        s=trace[n];
        InterlockedExchange(&busy,0);
    }else for(int i=0;i<n;i++)advance(&s,r,i*dt,dt);
    // Contact transitions are quantized to solver ticks, not movie frames.
    float end=1-ease(time,2.79f,3.64f);
    s.arm.time=age;s.arm.travel*=end;s.arm.back*=end;s.arm.drop*=end;
    if(!s.release)s.tilt*=end;
    return s;
}

void skidLoad(LoadPose *p){
    float t=skidTime(p->track,p->phase);
    if(t<=0||(!dropped(p->track)&&t>=4))return;
    Skid s=skidAt(p->track,t);
    float alarm=clamp(3*s.arm.travel,0,1);
    p->tilt=s.tilt;
    p->prop=s.release?s.launch:mixV(p->prop,held(&s),ease(t,0,.18f)*(1-ease(t,3.64f,4)));
    float strain=s.deficit/.067f;
    p->gripBias=-.39f*strain*p->force;
    p->effort=clamp(p->effort+.23f*alarm+.18f*strain,0,1);
    p->focus+=.69f*alarm;
    p->twist+=.66f*s.tilt;
    if(!s.release)return;
    float off=t-s.release,relax=1-ease(off,.04f,.64f);
    p->force=p->compression=p->gripBias=0;
    p->reaction=vec(0,0,0);
    p->grip=1-ease(off,0,.085f);
    p->reach=1-ease(off,.075f,.72f);
    p->lift=p->reach;
    p->effort*=relax;
    p->squat*=relax;p->lean*=relax;p->twist*=relax;
    p->recoil=ease(off,0,.13f)*(1-ease(off,.13f,.51f));
    p->focus=.94f*(1-ease(off,1.92f,2.78f));
}
static void foot(LegPose *leg,float offset,float amount){
    float arc=4*amount*(1-amount);
    leg->sole.y+=offset;
    leg->flight=clamp(leg->flight+arc,0,1);
    leg->sole.z+=.056f*arc;
}
void skidBody(BodyMotion *m,const Route *r,const Skid *s,BOOL helper){
    const BraceState *q=&s->arm;
    float t=q->time;
    if(t<=0||t>=4)return;
    if(helper){
        const Footing *f=&r->carry.skid;
        float u=s->stride/clamp(-f->offset.y-.746f,.001f,.365f);
        float yield=clamp(q->back*11,0,1);
        m->center.y+=.92f*s->stride-q->back;
        float heightDiff=clamp(f->height-r->carry.height,0,.14f);
        m->center.z-=(.058f+1.14f*heightDiff)*u+.047f*yield;
        m->lean=.46f*q->reach-.14f*yield;
        m->effort=clamp(q->normal/180+.26f*u,0,1);
        foot(m->leg+1,s->stride,u);
        m->bank=-.034f*u;
        return;
    }
    m->center.y-=.30f*q->travel;
    m->lean-=.67f*q->travel;
    m->center.z-=.73f*q->drop;
    m->bank-=.17f*q->travel;
    float step=ease(t,.26f,.60f)*(1-ease(t,1.70f,2.16f));
    float recover=ease(t,1.05f,1.55f);
    foot(m->leg,-s->step*step,step);
    foot(m->leg+1,s->shoe*(1-recover),recover);
    if(s->plant){
        m->center.x-=.169f*s->plant;
        m->center.y+=.093f*s->plant;
        m->center.z-=(.217f+.00028f*s->benchForce)*s->plant;
        m->lean+=.78f*s->plant;
        m->bank+=.16f*s->plant;
        m->effort+=.0038f*s->benchForce;
    }
}

BOOL skidTests(void){
    Route r={0};
    r.carry.capacity=25;r.carry.mass=20;
    Footing *f=&r.carry.skid;
    *f=(Footing){.assist=1,.offset={0,-.94f,0},.width=.91f,.height=.95f};
    Skid peak=skidAt(&r,.59f),saved=skidAt(&r,4);
    if(!peak.arm.first||peak.arm.normal<80||peak.shoe<.16f||peak.arm.back<.01f||
        saved.release||saved.tilt||saved.arm.travel||saved.arm.reach)return FALSE;
    f->assist=0;
    Skid solo=skidAt(&r,4);
    if(solo.arm.first||!solo.box.rest||skidAt(&r,solo.release+1).benchForce<=0)return FALSE;
    f->assist=1;f->offset.y=-1.65f;
    Skid late=skidAt(&r,4);
    if(late.arm.first||late.release!=solo.release||!late.box.rest)return FALSE;
    f->offset.y=-.94f;f->wet=1;
    Skid wet=skidAt(&r,4);
    if(!wet.arm.first||!wet.box.rest||wet.release>=solo.release||!wet.release)return FALSE;
    for(int i=0;i<=960;i++){
        Skid a=skidAt(&r,i/240.f);
        if(a.benchForce||a.arm.friction>.48f*a.arm.normal||(a.release&&flightGap(&a.box)<-.00002f))return FALSE;
    }
    f->wet=0;
    if(skidAt(&r,.59f).arm.normal!=peak.arm.normal)return FALSE;
    r.carry.mass=8;f->assist=0;
    return !skidAt(&r,4).release;
}
