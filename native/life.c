#include "life.h"
#include "walk.h"
#include "team.h"
#include "brace.h"
#include "tumble.h"
#include "drama.h"

// Keep one bounded history per cast slot. It can be replayed backwards
// without integrating twice, advancing someone else's clock or reading
// poses from a previous shot. Only cues relevant to this actor are keys.
typedef struct {
    int first,last,action,speech;
    int beat;
    Pose from;
    union { WalkPlan walk; DropCue balance; };
} Cue;
typedef struct {
    U64 portrait;
    U32 surfaces;
    Physique traits;
    int id,fps,frames,appearance,keys,height,build,count;
    Cue cue[BEATS];
    LifeSample state[MAX_FRAMES];
} Track;
static Track tracks[OBJECTS];
static float ease(float t){t=clamp(t,0,1);return t*t*(3-2*t);}
static float follow(float x,float y,float attack,float releaseTime,float dt){
    return x+(y-x)*dt/(dt+(y>x?attack:releaseTime));
}
static float wave(float t,float start,float end){
    float v=clamp((t-start)/(end-start),0,1);
    return 16*v*v*(1-v)*(1-v);
}
static float randomUnit(U32 *state){
    *state=*state*1664525u+1013904223u;
    return (*state>>8)*(1.f/16777216.f);
}
static BOOL same(const void *a,const void *b,int bytes){
    for(int i=0;i<bytes;i++)if(((const U8 *)a)[i]!=((const U8 *)b)[i])return FALSE;
    return TRUE;
}
static BOOL updateKey(Track *t,const Project *p,int i){
    const Profile *role=p->profiles+i;
    const Object *o=p->obj+i;
    int keyed=o->walk||o->count>1;
    BOOL change=t->id!=o->id||t->portrait!=role->photo||t->fps!=p->fps||t->frames!=p->frames||
        t->appearance!=o->appearance||t->keys!=keyed||t->height!=role->shape.height||
        t->build!=role->shape.build||!same(&t->traits,&role->physique,sizeof(Physique));
    int count=0;
    BOOL hasDrop=FALSE;
    for(int j=0;j<p->drama.count;j++){
        const Beat *b=p->drama.beats+j;
        const Route *r=p->routes+j;
        if(b->actor!=o->id&&!teamMember(b,r,o->id)&&!braceMember(b,o->id))continue;
        Cue *cue=t->cue+count++;
        if(b->action==TUMBLE)hasDrop=TRUE;
        int speaks=b->actor==o->id&&*b->line;
        if(!change)change=cue->first!=b->first||cue->last!=b->last||cue->action!=b->action||
            cue->speech!=speaks||(b->action==WALK_TO&&!same(&cue->walk,&r->walk,sizeof(WalkPlan)))||
            (b->action==TUMBLE&&(cue->beat!=j||!same(&cue->from,&b->from,sizeof(Pose))))||
            ((b->action==STEADY_SELF||b->action==TUMBLE)&&!same(&cue->balance,&r->drop,sizeof(DropCue)));
        if(change){
            cue->first=b->first;cue->last=b->last;cue->action=b->action;cue->speech=speaks;
            if(b->action==WALK_TO)cue->walk=r->walk;
            if(b->action==STEADY_SELF||b->action==TUMBLE)cue->balance=r->drop;
            cue->beat=j;cue->from=b->from;
        }
    }
    // A wall or a change in traction can change the timing of impact
    // without changing the editor's action list.
    if(hasDrop){
        U32 key=0;
        for(int j=0;j<p->count;j++)if(p->obj[j].type==BOX||p->obj[j].type==GROUND)
            key=key*16777619u^digest(p->obj+j,sizeof(Object));
        if(key!=t->surfaces){change=TRUE;t->surfaces=key;}
    }
    if(!change&&count==t->count)return FALSE;
    t->count=count;t->id=o->id;t->portrait=role->photo;t->traits=role->physique;
    t->fps=p->fps;t->frames=p->frames;t->keys=keyed;t->appearance=o->appearance;
    t->height=role->shape.height;t->build=role->shape.build;
    return TRUE;
}
// Use measured support, limb recruitment, speed and perturbation for
// dynamic takes. Other actions supply a bounded effort envelope.
static float exertion(const Cue *c,int frame,int fps,float w,float h,float *alert){
    if(!c)return 0;
    int tick=frame-c->first;
    if(c->action==WALK_TO){
        const WalkFrame *f=walkAt(&c->walk,tick);
        if(!f)return 0;
        const BalanceFrame *b=&f->body;
        float recruit=0;
        for(int k=0;k<2;k++){
            const Synergy *g=f->pool+k;
            recruit+=.24f*g->support+.14f*g->propel+.13f*g->brake+.11f*g->stabilize+.09f*g->clear;
        }
        *alert=clamp(f->startle+.34f*(f->slipRisk[0]+f->slipRisk[1]),0,1);
        float load=b->mass/(72*w*w*h*relativeLevel(c->walk.physique.strength));
        return load*(.33f*root(dot(b->velocity,b->velocity))+recruit+.48f*b->response);
    }
    if(c->action==STEADY_SELF){
        Route r={.drop=c->balance};
        Beat b={0};
        const BalanceFrame *body=balanceAt(&b,&r,tick,fps,w,h);
        if(!body)return 0;
        *alert=clamp(body->response*1.5f,0,1);
        return .68f*body->response+.36f*root(dot(body->velocity,body->velocity));
    }
    float u=(float)tick/maxI(1,c->last-c->first);
    float effort=ease(6*u)*ease(6*(1-u));
    switch(c->action){
        case STUMBLE:*alert=wave(u,0,.56f);return .71f*effort;
        case HAUL:case TEAM_LIFT:case LIFT_CRATE:return .80f*effort;
        case APPROACH:return .49f*effort;
        case SIT_DOWN:case STAND_UP:return .45f*effort;
        case GREET:case LIFT_CUP:case LIFT_BOTTLE:case FACE_ACTOR:return .15f*effort;
        default:return 0;
    }
}
static BOOL rests(const Cue *c){
    return !c||c->action==STAY||c->action==GREET||c->action==OFFER_LIFT||
        c->action==OFFER_SPOT||c->action==UNSTEADY;
}
// An impact may start and end between two film frames. Sample all
// contact ticks since the previous exposure, never future contacts.
static float fallEffort(const Project *p,int i,const Cue *c,int j,LifeSample *sample,float *alert,float *impact,float *brace){
    static DropScene scene;
    int local=j-c->first;
    if(!local)prepareDrop(&scene,p,i,p->drama.beats+c->beat);
    int tick=(local*DROP_HZ+p->fps/2)/p->fps;
    int first=local?((local-1)*DROP_HZ+p->fps/2)/p->fps+1:0;
    const DropSample *f=dropAt(&scene,tick);
    if(!f)return 0;
    float mass=scene.entry.mass?scene.entry.mass:72*scene.width*scene.width*scene.height;
    float reaction=0;
    for(const DropSample *q=f-(tick-first);q<=f;q++){
        float load=clamp(q->normal-1.25f*mass*9.81f,0,80000);
        float palm=q->palmWall[0]+q->palmWall[1];
        reaction+=(load+1.4f*palm)/DROP_HZ;
        *brace=clamp(palm/120.f,*brace,1);
    }
    *impact=clamp(reaction/(.43f*mass),0,1);
    *alert=clamp(.64f*f->guard+.60f*(*impact)+.31f*(*brace),0,1);
    sample->falling=TRUE;
    Vec neck=sub(f->pos[D_HEAD],mul(f->head.up,.113f*scene.height));
    sample->neck=add(c->from.position,turn(neck,c->from.angle));
    sample->heading=c->from.angle+stageHeading(vec(0,0,0),f->head.front,0);
    float rising=f->phase>=RISE_PUSH&&f->phase<=RISE_EXTEND?.46f:.0f;
    return clamp(.39f*f->guard+.38f*root(2*f->energy/mass)+.31f*(*brace)+.25f*(*impact)+rising,0,1);
}
static void simulate(Track *t,const Project *p,int actor){
    U32 seed=(U32)t->portrait^(U32)(t->portrait>>32)^((U32)t->id*2654435761u);
    float dt=1.f/t->fps,w=t->build?.0096f*t->build:(t->appearance?.91f:1);
    float h=t->height?t->height/180.f:(t->appearance?.949f:1);
    float restRate=.30f*(randomUnit(&seed)-.5f);
    float restingPulse=.18f*(randomUnit(&seed)-.5f);
    float phase=2*PI*randomUnit(&seed);
    float target=0,shift=0,speed=0,preference=0,change=0;
    float quietSince=0,nextSwallow=3.4f+3*randomUnit(&seed),swallow=-1;
    float sigh=-2,fidget=-2,nextHand=1.1f+1.7f*randomUnit(&seed);
    float breath=0,beat=0,work=0,alert=0;
    float flinch=0,brace=0,pant=0;
    int hand=0,n=0;
    for(int j=0;j<t->frames;j++){
        float time=j*dt;
        while(n<t->count&&t->cue[n].last<j){
            if(!rests(t->cue+n)){
                quietSince=time-dt;
                if(work>.18f){
                    sigh=time+.09f;
                    nextSwallow=time+1.04f+.36f*randomUnit(&seed);
                }
            }
            n++;
        }
        const Cue *next=n<t->count?t->cue+n:NULL;
        const Cue *c=next&&next->first<=j?next:NULL;
        float quiet=rests(c)&&!t->keys?ease((time-quietSince)/.61f):0;
        BOOL freeMouth=!(c&&c->speech);
        // Release even when an idle or speaking beat directly touches
        // the next action. Do not start swallowing into a spoken line.
        float mouth=freeMouth?1.f:0;
        for(int m=n;m<t->count&&t->cue[m].first<=j+t->fps/2;m++){
            float lead=(t->cue[m].first-j)*dt;
            if(!rests(t->cue+m))quiet*=ease(lead/.41f);
            if(t->cue[m].speech)mouth*=ease(lead/.48f);
        }
        LifeSample *s=t->state+j;
        *s=(LifeSample){0};
        float alarm=0,hit=0,wall=0;
        BOOL fall=c&&c->action==TUMBLE;
        float effort=fall?fallEffort(p,actor,c,j,s,&alarm,&hit,&wall):exertion(c,j,t->fps,w,h,&alarm);
        Physique traits=c&&c->action==WALK_TO?c->walk.physique:fall?c->balance.physique:t->traits;
        float endurance=relativeLevel(traits.endurance);
        work=follow(work,clamp(effort/endurance,0,1),.85f,3.15f/endurance,dt);
        alert=follow(alert,alarm,.047f,.54f,dt);
        brace=follow(brace,wall,.034f,.14f,dt);
        flinch=follow(flinch,hit,.009f,.117f,dt);
        float demand=fall?clamp(.65f*work+.5f*alarm+.5f*flinch,0,1):0;
        pant=follow(pant,demand,.23f,3.65f/endurance,dt);
        // Integrate frequency, never multiply the current workload by
        // elapsed time. Offsets are relative to the original organ clocks.
        if(j){
            breath+=dt*(restRate+.97f*work+.25f*alert+.046f*sine(.77f*time+phase)+1.91f*pant);
            beat+=dt*(restingPulse+.72f*work+.36f*alert+.022f*sine(1.64f*time+breath));
        }
        float chest=sine(1.64f*time+t->appearance+breath);
        if(time>=change){
            float bias=randomUnit(&seed);
            preference=(preference>0?-1:preference<0?1:bias>.5f?1.f:-1.f)*(.009f+.014f*bias)*w;
            change=time+1.85f+2.3f*randomUnit(&seed);
        }
        if(quiet>.64f&&time>=nextSwallow&&mouth==1&&chest<.25f){
            swallow=time;
            nextSwallow=time+5.4f+5*randomUnit(&seed);
        }
        if(quiet>.58f&&time>=nextHand){
            hand=randomUnit(&seed)>.5f;fidget=time;
            nextHand=time+2.05f+2.33f*randomUnit(&seed);
        }
        // Quiet standing: regulate a small lateral transfer using ankle
        // pressure, then integrate the acceleration of the mass centre.
        // Pressure is bounded by the two stationary support points.
        float stance=.105f*w,z=.994f*h;
        target=follow(target,quiet*(preference+.002f*chest),.42f,.42f,dt);
        float command=24*(target-shift)-8.9f*speed;
        float cop=clamp(shift-command*z/9.81f,-stance,stance);
        speed+=dt*9.81f*(shift-cop)/z;
        shift+=dt*speed;
        s->flinch=flinch;s->bracing=brace;s->pant=pant*mouth;
        s->breath=breath;s->beat=beat;s->work=work;s->alert=alert;s->quiet=quiet;
        s->swallow=mouth*quiet*.69f*wave(time,swallow,swallow+.46f);
        s->sigh=mouth*quiet*work*wave(time,sigh,sigh+1.17f);
        s->restTurn=quiet*(.016f*sine(1.07f*time+phase)+.009f*chest-.35f*shift);
        for(int k=0;k<2;k++){
            float start=fidget+(k==hand?0:.15f);
            float touch=wave(time,start,start+.73f);
            s->finger[k]=quiet*(.037f*chest+touch*(k==hand?.245f:.046f));
        }
        s->shift=shift*quiet;s->pressure=cop*quiet;s->rate=speed*quiet;
        // After the last exposure, hair remains attached to the landed
        // neck. Only a completed rise can resume standing weight shifts.
        if(!c&&n&&t->cue[n-1].action==TUMBLE){
            const Cue *end=t->cue+n-1;
            const LifeSample *rest=t->state+end->last;
            s->held=TRUE;s->neck=rest->neck;s->heading=rest->heading;
            if(end->balance.rise&&n>=2&&t->cue[n-2].action==WALK_TO&&t->cue[n-2].walk.interrupted){
                float lift=quiet*chest*(.002f+.004f*s->pant);
                s->neckShift=vec(.82f*s->shift,.006f*s->sigh-.32f*lift,lift-.003f*s->sigh);
                s->nod=quiet*(.033f*chest*s->pant-.065f*s->sigh-.048f*s->swallow);
                s->neck=add(s->neck,turn(s->neckShift,p->drama.beats[end->beat].to.angle));
                s->heading+=s->restTurn/DEG;
            }
        }
    }
}
const LifeSample *lifeTrack(const Project *p,int actor){
    Track *t=tracks+actor;
    if(updateKey(t,p,actor))simulate(t,p,actor);
    return t->state;
}
void lifeFace(Expression *e,const LifeSample *s){
    e->breathOffset=s->breath;e->pulseOffset=s->beat;e->exertion=s->work;
    e->restTurn=s->restTurn;
    e->inhalation+=clamp(.67f*s->sigh+.19f*s->alert,0,1)*(1-e->inhalation);
    e->swallow+=s->swallow*(1-e->swallow)*(1-e->jaw);
    e->flare+=.18f*s->work*(1-e->flare);
    e->lidDrop+=.31f*s->swallow*(1-e->lidDrop);
    e->pitch-=.041f*s->swallow+.037f*s->sigh;
    e->roll+=.19f*s->shift;
    for(int k=0;k<2;k++)e->finger[k]=s->finger[k];
}
void lifeStance(BodyMotion *m,const LifeSample *s,float width,float seat){
    if(!s->quiet||m->walking||m->driven||m->load.kind||seat>0)return;
    float transfer=s->shift/width;
    m->center.x+=s->shift;
    m->center.z-=.16f*transfer*transfer+.003f*s->sigh;
    m->rightSupport=clamp(.5f+s->pressure/(.21f*width),0,1);
    m->pressure=mixV(m->leg[0].sole,m->leg[1].sole,m->rightSupport);
    m->pelvicRoll-=.71f*transfer;
    m->roll+=.39f*transfer+.08f*s->rate;
    m->twist+=.50f*transfer;
    m->lean+=.026f*s->sigh;
    for(int k=0;k<2;k++){
        float side=k?1.f:-1.f;
        LegPose *leg=m->leg+k;
        leg->reaction=k?m->rightSupport:1-m->rightSupport;
        Vec joint=vec(.084f*width*side*cosine(m->pelvicRoll),0,-.084f*width*side*sine(m->pelvicRoll));
        leg->hip=add(m->center,joint);
        solveKnee(leg,m->kneeTurn[k]);
        m->restArm[k]=-.42f*transfer+.085f*s->finger[k];
        m->restElbow[k]=.22f*s->finger[k]+.045f*s->sigh;
        m->blade[k]=vec(.14f*transfer*side,.003f*s->sigh-.065f*side*transfer,.31f*transfer);
    }
}
