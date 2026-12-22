#include "team.h"

// The two long faces share one centre of mass and one angular momentum.
// Vertical forces are applied at the actual rail arms. Only compressive
// floor/bench impulses are allowed. Rebuild at fixed substeps on any seek.
static const float gravity=9.81f,halfZ=.1225f,halfY=.152f;
static const float inverseRadius2=78.0f; // 1 / (Ixx / mass) for the wooden case
static const float startWalk=TEAM_START,endMargin=TEAM_FINISH;
static float smooth(float x){
    x=clamp(x,0,1);
    return x*x*x*(10+x*(6*x-15));
}
static float window(float s,float a,float b){return smooth((s-a)/(b-a));}
static float distance(Vec d){return root(dot(d,d));}
int teamStrides(const TeamLift *t){
    float arc=distance(t->bow)+TEAM_STAND*DEG*root(t->alignment*t->alignment);
    return maxI(2,(int)((distance(sub(t->end,t->start))+arc)/.224f+.999f));
}
float teamDuration(const TeamLift *t,int fps){
    float ratio=t->mass/(t->capacity[0]+t->capacity[1]);
    int n=teamStrides(t);
    float duration=startWalk+endMargin+n*(.53f+.23f*ratio);
    if(t->crossing.stride){
        int left=n-t->crossing.stride-1;
        duration=t->crossing.onset+REBALANCE+endMargin;
        if(t->crossing.knees)duration+=STAND_UP_TIME;
        if(!t->crossing.lower&&left)duration+=t->crossing.walk*left/n+.25f;
    }
    return (float)(int)(duration*fps+.9999f)/fps;
}
// The helper's unloading pulse is independent of wetness of the short
// solo handle. Fingers stay hooked as the grip yields, then take up load.
static float yieldAt(const TeamLift *t,float s){
    if(t->strategy!=TEAM_YIELD)return 0;
    float age=s-3.30f;
    return window(age,0,.056f)*(1-window(age,.082f,.178f));
}
static float drive(const TeamLift *t,int i,float time,float z,const TeamState *q){
    float speed=q->velocity,angle=q->angle,omega=q->spin;
    float left=t->seconds-time-(t->crossing.knees?STAND_UP_TIME:0);
    float lag=i?.146f+.054f*clamp(1-t->capacity[1]/t->capacity[0],0,1):0;
    float take=window(time,1.28f+lag,1.64f+lag)*window(left,1.24f,1.61f);
    if(!take)return 0;
    // The late lifter catches up as both carriers match the lift speed.
    float follow=lag*(1-.90f*window(time,1.80f,2.52f));
    float goal=.93f*window(time-follow,1.64f,3.08f);
    goal-=q->motion.carrier[i].dip;
    if(t->crossing.lower)goal=(goal+.008f)*window(left,1.68f,3.64f)-.008f;
    else goal-=.136f*(1-window(left,1.63f,2.63f));
    float walk=t->crossing.stride?teamProgress(t,time/t->seconds):
        window(time,startWalk,t->seconds-endMargin);
    float stride=2*PI*teamStrides(t)*walk;
    goal-=.004f*(1-cosine(2*stride));
    float side=i?1.f:-1.f;
    float h=RAIL_Z-halfZ;
    float arm=side*RAIL_Y*cosine(angle)-h*sine(angle);
    float railZ=z+side*RAIL_Y*sine(angle)+h*cosine(angle);
    float v=speed+omega*arm;
    float accel=gravity+172*(goal+RAIL_Z-railZ)-17*v;
    // Reduce the lead's upward pull when a height difference is sensed.
    // A short partner release transfers load before the partner regains it.
    float lower=clamp(-angle*4,0,1);
    float response=i?1+.18f*lower:1-.23f*lower;
    float limit=t->capacity[i]*gravity*1.16f;
    if(i)limit+=(.195f*t->mass*gravity-limit)*yieldAt(t,time);
    float catchUp=i?0:.13f*t->mass*gravity*yieldAt(t,time-.045f);
    return take*clamp(.5f*t->mass*accel*response+catchUp,0,limit);
}
static void integrate(const TeamLift *t,TeamState *q,float s,float dt){
    if(t->crossing.stride)tandemStep(t,q,s,dt);
    float a=q->angle,c=cosine(a),sn=sine(a);
    float z=q->bottom+halfZ*c;
    float torque=0,force=0;
    for(int i=0;i<2;i++){
        float f=drive(t,i,s,z,q);
        q->force[i]=f;force+=f;
        torque+=f*((i?RAIL_Y:-RAIL_Y)*c-(RAIL_Z-halfZ)*sn);
    }
    q->spin+=dt*(torque*inverseRadius2/t->mass-1.8f*q->spin);
    q->velocity+=dt*(force/t->mass-gravity);
    z+=dt*q->velocity;
    a+=dt*q->spin;
    sn=sine(a);c=cosine(a);
    float surface=t->crossing.lower||s<t->seconds-endMargin?0:.8f;
    float edge=halfY*(sn<0?-sn:sn);
    float gap=z-halfZ*c-edge-surface;
    q->support=0;
    if(gap<=0){
        z-=gap;
        if(edge<.00015f&&q->spin*q->spin<.0225f){
            // Both rims are supported. Stop chatter only if the centre
            // of pressure can stay between the two contact lines.
            float residual=-q->velocity*t->mass/dt;
            if(residual>0&&residual*halfY>=root(torque*torque)){
                q->support=residual;q->velocity=q->spin=a=0;
                z=surface+halfZ;c=1;
            }
        }
        if(!q->support){
            float arm=(sn>0?-halfY:halfY)*c+halfZ*sn;
            float approach=q->velocity+arm*q->spin;
            if(approach<0){
                float impulse=-approach/(1+arm*arm*inverseRadius2);
                q->support=impulse*t->mass/dt;
                q->velocity+=impulse;q->spin+=impulse*arm*inverseRadius2;
            }
        }
    }
    q->angle=a;q->bottom=z-halfZ*c;
    // Only a resting, fully supported case can free a hand for bracing.
    if(t->crossing.knees&&!q->motion.settled&&s>t->crossing.onset&&a==0&&
       q->bottom==0&&q->support>0&&q->force[0]+q->force[1]==0)
        q->motion.settled=s+dt;
}
enum { HZ=240 };
static TeamState solve(const TeamLift *t,float seconds,BOOL *valid){
    TeamState q={0};q.support=t->mass*gravity;
    const float dt=1.f/HZ;
    for(int k=HZ;k*dt<seconds;k++){
        float s=k*dt;
        integrate(t,&q,s,(k+1)*dt<=seconds?dt:clamp(seconds-s,0,dt));
        if(valid){
            // Reserve 4 cm of clearance above the table for the traverse.
            float rim=q.bottom-halfY*root(sine(q.angle)*sine(q.angle));
            if(!(q.angle>=-.32f&&q.angle<=.32f&&rim>-.0001f)||
               (!t->crossing.lower&&s>=startWalk&&s<=t->seconds-endMargin&&rim<.84f&&
                (!t->crossing.stride||s<t->crossing.onset||s>t->crossing.onset+REBALANCE))){
                *valid=FALSE;break;
            }
        }
    }
    return q;
}
BOOL teamPossible(const TeamLift *t){
    if(t->mass>2*t->capacity[0]||t->mass>2*t->capacity[1])return FALSE;
    BOOL ok=TRUE;
    TeamState q=solve(t,t->seconds,&ok);

    return ok&&q.support>0&&q.angle==0&&q.motion.lower==t->crossing.lower&&
        q.motion.knees==t->crossing.knees&&(!t->crossing.knees||
        (q.motion.settled>0&&q.motion.settled<t->seconds-3.70f))&&
        (t->crossing.lower?q.bottom==0:q.bottom>.7999f&&q.bottom<.8001f);
}
TeamState teamSample(const TeamLift *t,float phase){
    // Cloth, limbs and cameras request the same substeps many times.
    // Cache one short trajectory, keyed only by solver inputs. A worker
    // contending with the preview can replay locally without waiting.
    static TeamState trace[22*HZ+1];
    static TeamLift key;
    static LONG busy;
    static int through;
    float seconds=clamp(phase,0,1)*t->seconds;
    if(seconds<=1)return (TeamState){.support=t->mass*gravity};
    if(seconds>22||InterlockedCompareExchange(&busy,1,0))return solve(t,seconds,NULL);
    if(!through||key.seconds!=t->seconds||key.strategy!=t->strategy||key.mass!=t->mass||
       key.capacity[0]!=t->capacity[0]||key.capacity[1]!=t->capacity[1]||teamStrides(&key)!=teamStrides(t)||
       !sameFooting(&key.crossing,&t->crossing)||
       (t->crossing.stride&&distance(sub(key.end,key.start))!=distance(sub(t->end,t->start)))){
        key=*t;through=HZ;trace[HZ]=(TeamState){.support=t->mass*gravity};
    }
    float step=1.f/HZ;
    int n=(int)(seconds/step);
    while(n>HZ&&n*step>seconds)n--;
    while((n+1)*step<=seconds)n++;
    while(through<n){
        trace[through+1]=trace[through];
        integrate(t,&trace[through+1],through*step,step);
        through++;
    }
    TeamState q=trace[n];
    InterlockedExchange(&busy,0);
    if(n*step<seconds)integrate(t,&q,n*step,clamp(seconds-n*step,0,step));
    return q;
}
float teamProgress(const TeamLift *t,float phase){
    if(phase<=0)return 0; // docking is planned before the bench is chosen
    if(t->crossing.stride){
        float time=clamp(phase,0,1)*t->seconds;
        float age=time-t->crossing.onset;
        if(age<0)return window(time,startWalk,startWalk+t->crossing.walk);
        int k=t->crossing.stride,n=teamStrides(t);
        if(age<REBALANCE)return (k+window(age,0,1.04f))/n;
        if(t->crossing.lower||k+1==n)return (float)(k+1)/n;
        float u=window(time,t->crossing.onset+REBALANCE,t->seconds-endMargin);
        return (k+1+(n-k-1)*u)/n;
    }
    if(phase>=1)return 1;
    return window(phase*t->seconds,startWalk,t->seconds-endMargin);
}
Vec teamCenter(const TeamLift *t,float u){
    return add(mixV(t->start,t->end,u),mul(t->bow,4*u*(1-u)));
}
Vec teamBase(const TeamLift *t,float phase){
    Vec p=teamCenter(t,teamProgress(t,phase));
    TeamState q=teamSample(t,phase);
    if(t->crossing.stride)p=add(p,mul(sub(t->end,t->start),tandemOffset(t,&q.motion,phase)));
    p.z+=q.bottom;
    return p;
}
Pose teamActor(const Beat *b,const Route *r,int id,float phase){
    const TeamLift *t=&r->team;
    int peer=id==t->peer;
    Pose a=b->from;
    a.position=teamCenter(t,teamProgress(t,phase));
    if(peer)a.angle+=a.angle>180?-180.f:180.f;
    a.angle+=t->alignment*teamProgress(t,phase);
    a.position=add(a.position,turn(vec(0,-TEAM_STAND,0),a.angle));
    return a;
}
static void footwork(const TeamLift *t,LoadPose *p,Vec path,Vec bow){
    int n=teamStrides(t);
    float progress=teamProgress(t,p->phase),s=n*progress;
    if(s<=0||s>=n)return;
    int k=(int)s;
    int lead=path.x>0;
    for(int j=0;j<2;j++){
        float u=clamp(2*(s-k)-(j!=lead),0,1);
        float arc=4*u*(1-u);
        p->stance+=(j?-1:1)*arc*arc;
        // Hold each sole at its own world heading until the next step.
        // Rotating around the case also displaces the actor's root.
        float delta=(k+u*u*(3-2*u))/n-progress;
        p->footShift[j]=mul(path,delta);
        if(t->alignment){
            Vec stand=vec(0,-TEAM_STAND,0);
            p->footShift[j]=add(p->footShift[j],mul(bow,4*delta*(1-2*progress-delta)));
            p->footTurn[j]=delta*t->alignment;
            p->footShift[j]=add(p->footShift[j],sub(turn(stand,p->footTurn[j]),stand));
        }
    }
}
LoadPose teamLoad(const Beat *b,const Route *r,int peer,float phase){
    const TeamLift *t=&r->team;
    LoadPose p={0};
    p.haul=b;p.track=r;p.partner=peer;p.kind=LIFT_CRATE;
    p.phase=clamp(phase,0,1);p.seconds=t->seconds;p.mass=t->mass;
    float s=p.phase*p.seconds,left=p.seconds-s;
    TeamState q=teamSample(t,p.phase);
    p.pitch=peer?-q.angle:q.angle;
    p.prop=vec(0,TEAM_STAND,q.bottom);
    float lag=peer?.09f:0;
    // Use the remaining time for the rise after both palms have disengaged.
    // Do not change the pickup, lowering or the load-bearing phase.
    float extra=q.motion.settled?clamp(t->seconds-q.motion.settled-STAND_UP_TIME-1.01f,0,.45f):0;
    p.reach=window(s,.18f+lag,1.13f+lag)*window(left,.14f,1.01f+extra);
    float relax=peer?yieldAt(t,s):0;
    p.grip=window(s,1.13f+lag,1.28f+lag)*window(left,1.02f,1.23f)*(1-.53f*relax);
    p.force=q.force[peer];
    float held=window(s,.05f,1.02f)*window(left,.07f,.98f+extra);
    float height=clamp((q.bottom-RAIL_Y*sine(p.pitch))/.93f,0,1);
    p.lift=height*held;
    p.effort=clamp(.12f*p.grip+.88f*p.force/(gravity*t->capacity[peer]),0,1);
    p.compression=clamp(p.force/8200,0,.026f);
    p.squat=held*(1-.94f*height)+.06f*p.effort;
    float tall=clamp((t->height[peer]-1)/.14f,0,1);
    p.lean=held*(1.49f-1.31f*height)+.16f*tall*p.lift;
    p.focus=held*(1-.68f*height)+.32f*relax;
    float yaw=b->from.angle+t->alignment*teamProgress(t,phase);
    Vec path=turn(sub(t->end,t->start),-yaw),bow=turn(t->bow,-yaw);
    if(peer){path=mul(path,-1);bow=mul(bow,-1);}
    float start=startWalk,duration=t->seconds-endMargin-startWalk,fraction=1;
    if(t->crossing.stride){
        duration=t->crossing.walk;
        if(s>=t->crossing.onset+REBALANCE){
            start=t->crossing.onset+REBALANCE;
            duration=t->seconds-endMargin-start;
            fraction=duration>.1f?1-teamProgress(t,start/t->seconds):0;
            if(duration<.1f)duration=1;
        }
    }
    float u=clamp((s-start)/duration,0,1);
    float acceleration=60*u*(1-u)*(1-2*u)/(duration*duration);
    p.reaction=mul(path,-.5f*t->mass*acceleration*fraction);
    if(t->alignment){
        float speed=30*u*u*(1-u)*(1-u)/duration;
        float curve=(4-8*smooth(u))*acceleration-8*speed*speed;
        p.reaction=add(p.reaction,mul(bow,-.5f*t->mass*curve));
    }
    p.reaction.z=-p.force;
    if(t->crossing.stride&&s>=t->crossing.onset&&s<t->crossing.onset+REBALANCE)
        tandemPose(t,&q.motion,&p,path);
    else footwork(t,&p,path,bow);
    if(t->crossing.knees&&q.motion.settled)protectionLoad(t,&q,&p,path);
    return p;
}
BOOL teamDynamicsTests(void){
    TeamLift t={.start={0,0,0},.end={1,.18f,0},.mass=20,.capacity={25,19},.height={1,.95f}};
    t.seconds=teamDuration(&t,24);
    if(!teamPossible(&t))return FALSE;
    TeamState steady=teamSample(&t,3.38f/t.seconds);
    t.strategy=TEAM_YIELD;
    if(!teamPossible(&t))return FALSE;
    TeamState loss=teamSample(&t,3.38f/t.seconds);
    TeamState catchUp=teamSample(&t,3.48f/t.seconds);
    TeamState level=teamSample(&t,3.92f/t.seconds);
    if(loss.angle>=steady.angle-.025f||loss.force[1]>=.65f*steady.force[1]||
       catchUp.force[0]<=steady.force[0]*1.2f||level.angle*level.angle>.0001f)return FALSE;
    for(int i=15;i>=0;i--){
        float u=i/15.f;
        TeamState direct=solve(&t,u*t.seconds,NULL),cached=teamSample(&t,u);
        if(digest(&direct,sizeof direct)!=digest(&cached,sizeof cached))return FALSE;
    }
    t.mass=40;
    return !teamPossible(&t);
}
