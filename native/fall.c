#include "brace.h"
#include "drama.h"

static float ramp(float t,float a,float b){
    float s=clamp((t-a)/(b-a),0,1);
    return s*s*(3-2*s);
}
static float arc(float t){return 4*t*(1-t);}
static float square(float v){return v*v;}
static float norm(Vec v){return root(dot(v,v));}
static Vec reach(const struct Recovery *r,float x,float y){
    return add(r->base,turn(vec(x,y,0),r->fall.turn));
}

// Compare dissipatable work over the remaining step with kinetic energy.
// The first foot is already planted. A reachable wall retains priority.
void loseFooting(Exchange *x,const Brace *p,float t){
    struct Recovery *r=&x->balance;
    if(p->soleGrip<=0||p->wallId||p->event==PARTNER_PULL)return;
    float stop=dot(r->speed,r->speed)/(2*9.81f*p->soleGrip);
    float margin=.287f*p->height[0];
    if(stop<=margin)return;
    Fall *f=&r->fall;
    f->start=t;f->stop=stop;
    f->entry=r->center;f->velocity=r->speed;
    f->height=.994f-r->dip;f->initialDown=f->down=x->state.down;
    f->heading=r->heading;
    f->turn=clamp(stageHeading(vec(0,0,0),r->speed,0),-103,103);
    // Roll out over the slipping side, keeping the partner behind.
    f->travel=clamp(.18f+.24f*stop,.22f,.36f);
    r->base=add(f->entry,mul(unit(f->velocity),f->travel));
    r->landYaw=f->turn;r->closing=1;r->active=0;
    for(int k=0;k<2;k++){
        float side=k?1.f:-1.f;
        f->feet[k]=r->foot[k];f->footYaw[k]=r->yaw[k];
        f->hand[k]=reach(r,side*.221f*p->width[0],k==r->side?.515f:.477f);
        f->knee[k]=reach(r,side*.084f*p->width[0],.335f);
    }
}
// Elastic and viscous normal reactions, expressed per unit body mass.
// Contact can push but never pull. Damping is strongest on first loading.
static float support(float depth,float down,float k,float c,float limit){
    return ramp(depth,0,.008f)*clamp(depth*k+c*down,0,limit);
}
static void groundLoad(LinkSystem *s,int link,Vec lever,float load,float dt){
    Vec j=mul(cross(lever,vec(0,0,load)),dt);
    applyMoment(s,link,j);
    sumImpulse(&s->ground,&s->rounding,j);
}
void fallStep(Exchange *x,const Brace *p,float t,float dt){
    struct Recovery *r=&x->balance;
    Fall *f=&r->fall;
    LinkSystem *s=x->body;
    float age=f->age=t-f->start;
    float h=p->height[0],w=p->width[0],kg=72*w*w*h;
    float since=f->impact?t-f->impact:0;
    float push=ramp(since,.35f,.63f);
    f->rise=ramp(since,.48f,1.73f);
    float recovery=ramp(since,.32f,.54f);
    float rotate=ramp(age,.016f,.354f);
    r->heading=f->heading+(f->turn-f->heading)*rotate;
    // Arm recruitment precedes contact. A shorter time to impact shortens
    // the reach phase. The second palm follows the leading side.
    f->guard=ramp(age,.036f,.232f)*(1-ramp(since,.39f,.92f));
    float normal=0;
    for(int k=0;k<2;k++){
        float delay=k==r->side?0:.024f;
        float surface=handLimit(r,k);
        f->open[k]=ramp(age,.036f+delay,.307f+delay)*(1-ramp(since,.64f+delay,1.15f+delay));
        float palm=support(surface-f->height,f->down,36,5.9f,11.5f);
        float pad=support(.355f-f->height,f->down,184,9.3f,12);
        if(palm&&!f->impact)f->impact=t;
        f->palm[k]=kg*palm*(1-push);
        f->pad[k]=kg*pad*(1-recovery);
        normal+=f->palm[k]+f->pad[k];
        s->guard[k]=f->guard;
        s->cushion[k]=clamp(f->palm[k]/(kg*10),0,1);
        // Effective centres of the palm heel and the kneecap relative
        // to the wrist and knee, expressed in the original mark frame.
        float side=k?1.f:-1.f;
        groundLoad(s,WRIST_L+k,turn(vec(.009f*side,.025f,0),f->turn),f->palm[k],dt);
        groundLoad(s,TIBIA_L+k,turn(vec(.007f*side,-.016f,0),f->turn),f->pad[k],dt);
    }
    // A vertical servo recruits the legs only after the impact has
    // settled. Transfer force from hands and knees back onto the soles.
    float target=.344f+.65f*f->rise;
    float leg=clamp(9.81f+h*(160*(target-f->height)+23*f->down)-normal/kg,0,24);
    float brace=1.28f+2.4f*arc(ramp(age,0,.38f));
    float foot=kg*(brace+(leg-brace)*recovery);
    float load=normal+foot;
    if(load>f->peak)f->peak=load;
    f->impulse+=dt*(load-kg*9.81f);
    f->down+=dt*(9.81f-load/kg)/h;
    f->height-=dt*f->down;
    float crouch=1-ramp(since,.56f,1.40f);
    f->pitch=1.348f*ramp(age,.045f,.328f)*crouch;
    // Slide along the incoming velocity. Once the knee is down the
    // pelvis follows a 455 mm arc about the fixed kneecap.
    float speed=norm(f->velocity);
    float slideTime=clamp(age,0,.37f);
    float distance=speed*slideTime-.5f*p->soleGrip*9.81f*slideTime*slideTime;
    Vec next=mixV(f->entry,r->base,clamp(distance/f->travel,0,1));
    float pad=.057f*w;
    float offset=.335f-root(.455f*.455f-square(clamp(f->height-pad,0,.336f)));
    float pin=ramp(age,.205f,.332f)*(1-ramp(since,.56f,.93f));
    next=mixV(next,r->base,ramp(age,.20f,.38f));
    next=mixV(next,reach(r,0,offset),pin);
    r->speed=mul(sub(next,r->center),1/dt);r->center=next;
    r->dip=.994f-f->height;
    x->state.drop=r->dip;x->state.down=f->down;
    x->state.travel=r->center.y;x->state.velocity=r->speed.y;
    x->sideShift[0]=r->center.x;
    float lift[2];
    for(int k=0;k<2;k++){
        float side=k?1.f:-1.f;
        float slide=ramp(age,k==r->side?0:.038f,.354f);
        float step=k==r->side?ramp(since,.56f,.93f):ramp(since,1.01f,1.42f);
        float pitch=-1.08f;
        float ankle=-.201f*w*sine(pitch)+.092f*cosine(pitch);
        float y=.335f-root(.455f*.455f-square(ankle-pad))-.201f*w*(1-cosine(pitch))+.092f*sine(pitch);
        Vec folded=reach(r,.084f*side*w,y);
        Vec stand=reach(r,.105f*side*w,.045f*side);
        r->foot[k]=mixV(mixV(f->feet[k],folded,slide),stand,step);
        r->yaw[k]=f->footYaw[k]+(f->turn-f->footYaw[k])*slide;
        f->roll[k]=pitch*slide*(1-step);
        lift[k]=(k!=r->side?arc(slide):0)+arc(step);
        f->sole[k]=lift[k];
        float angle=.96f*ramp(age,0,.39f)*(1-f->rise);
        s->rate[k]=(angle-s->flexion[k])/(.046f+dt);
        s->flexion[k]+=dt*s->rate[k];
    }
    // Unload before toe-off and regain support only after touchdown.
    float trail=ramp(age,0,.038f)*(1-ramp(age,.354f,.426f));
    float first=ramp(since,.48f,.56f)*(1-ramp(since,.93f,.99f));
    float second=ramp(since,.95f,1.01f)*(1-ramp(since,1.42f,1.5f));
    float right=.5f+(r->side?1:-1)*.5f*(trail+second-first);
    r->cop=vec(0,0,0);
    for(int k=0;k<2;k++){
        float share=k?right:1-right;
        float toe=clamp(-f->roll[k]/1.08f,0,1);
        struct Sole *shoe=r->shoe+k;
        *shoe=(struct Sole){0};
        shoe->normal=foot*share;
        shoe->toes=shoe->normal*toe;
        shoe->heel=.66f*(shoe->normal-shoe->toes);
        shoe->inner=shoe->outer=.5f*(shoe->normal-shoe->toes-shoe->heel);
        solePressure(shoe,w);
        shoe->point=add(r->foot[k],turn(vec(0,.18f*w*toe,0),r->yaw[k]));
        r->cop=add(r->cop,mul(shoe->point,share));
        s->plantar[k]=cross(sub(shoe->point,r->foot[k]),vec(0,0,shoe->normal));
        s->load[k]=clamp((shoe->normal+f->pad[k])/(kg*9.81f),0,1);
    }
    turnLinks(s,1-right,right,dt);
}
void fallPose(BodyMotion *m,const Exchange *x){
    const struct Recovery *r=&x->balance;
    const Fall *f=&r->fall;
    float u=ramp(f->age,0,.3f),a=ramp(f->age,0,.13f);
    m->center=mixV(m->center,vec(r->center.x-.009f*f->rise,r->center.y,f->height),a);
    m->lean+=u*(sine(f->pitch)/cosine(f->pitch)-m->lean);
    m->twist+=u*(r->heading*DEG-m->twist);
    m->pelvis+=u*(r->heading*DEG-m->pelvis);
    m->roll*=1-u;m->pelvicRoll*=1-u;m->bank*=1-u;
    m->headPitch+=u*(-.67f*f->pitch-m->headPitch);
    m->fold=u*(1-f->rise);
    m->neckYaw+=u*(.73f*r->heading*DEG-m->neckYaw);
    m->effort+=u*((1-f->rise)*.85f-m->effort);
    for(int k=0;k<2;k++){
        LegPose *l=m->leg+k;
        l->kneeLoad=f->pad[k];
        l->flight=f->sole[k];l->pitch=f->roll[k];
        l->sole.z=.069f*l->flight;
        m->kneeTurn[k]+=u*(.58f*r->heading*DEG-m->kneeTurn[k]);
    }
}
