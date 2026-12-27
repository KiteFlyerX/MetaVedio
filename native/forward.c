#include "forward.h"
#include "dynamics.h"
#include "tumble.h"

// The translation is a reduced centroidal model. The 14 rotating links
// account for the moment of the very same two ground forces about the
// mass centre. The shoe targets are the only position-controlled DOFs.
static const float dt=1.f/BALANCE_HZ;
static float magnitude(Vec a){return root(dot(a,a));}
static Vec flat(Vec a){a.z=0;return a;}
static Vec limited(Vec v,float length){
    float n=magnitude(v);
    return n>length?mul(v,length/n):v;
}
static float smooth(float u){u=clamp(u,0,1);return u*u*(3-2*u);}
static Vec shoe(int k,float width){return mul(vec(.105f*width,.045f,0),k?1.f:-1.f);}
typedef struct {Vec offset,speed,tilt,spin;} Sense;
typedef struct {
    LinkSystem body;
    Sense delay[REFLEX_TICKS];
    Vec position,speed,foot[2],mark,from,to,ankle;
    float mass,activity,flight,settle,interval;
    int steps,moving,closing,landed;
} Posture;

static void standing(Posture *s,float w,float h){
    memset(s,0,sizeof *s);
    setupLinks(&s->body,w,h);
    s->body.routed=1;
    s->mass=72*w*w*h;
    s->position.z=.994f*h;
    s->foot[0]=shoe(0,w);s->foot[1]=shoe(1,w);s->moving=-1;
}
// At ankle height the extrapolated mass centre also includes the spin
// that braking the chest will transfer back into translation.
static Vec capture(Sense sense,float height,float mass){
    Vec v=add(sense.speed,mul(vec(sense.spin.y,-sense.spin.x,0),1/(mass*height)));
    return add(sense.offset,mul(v,root(height/9.81f)));
}
static void beginStep(Posture *s,int foot,Vec landing,int closing){
    s->moving=foot;
    s->from=s->foot[foot];s->to=landing;
    s->closing=closing;
    s->flight=-5*dt; // transfer load before the shoe starts to travel
    s->interval=.131f+.15f*magnitude(sub(landing,s->from));
}
// Select the free foot from the sensed escape direction. A second
// transfer can narrow a wide stance once the leading foot is loaded.
static void foothold(Posture *s,Vec escape,Vec velocity){
    float w=s->body.breadth,h=s->body.stature;
    s->settle+=dt;
    if(s->moving<0){
        Vec split=sub(s->foot[1],s->foot[0]);
        Vec gap=sub(split,mul(shoe(1,w),2));
        float risk=magnitude(vec(escape.x/(.104f*w),escape.y/(escape.y>0?.104f*w:.083f*w),0));
        // An extrapolation toward the trailing shoe is still over the
        // double-support polygon. Do not lift the lead foot again.
        BOOL wide=magnitude(gap)>.04f;
        int next=!s->landed;
        Vec trailing=mul(gap,s->landed?-1.f:1.f);
        BOOL returning=wide&&dot(escape,trailing)>0&&magnitude(escape)<magnitude(gap)+.065f*w;
        if(risk>1&&s->settle>.09f&&!returning){
            int k=escape.x*escape.x>escape.y*escape.y?escape.x>0:escape.y<0;
            if(wide)k=next;
            Vec target=add(s->mark,add(escape,mul(unit(escape),.081f*h)));
            target.x+=shoe(k,w).x;
            beginStep(s,k,target,0);
        }else if(wide&&s->settle>.19f&&risk<.92f){
            int k=next;
            Vec other=sub(s->foot[!k],shoe(!k,w));
            beginStep(s,k,add(other,shoe(k,w)),1);
        }else return;
    }
    int k=s->moving;
    s->flight+=dt;
    float u=clamp(s->flight/s->interval,0,1);
    if(!s->closing&&u<.65f){
        Vec target=add(s->mark,add(escape,limited(mul(velocity,.17f),.070f*h)));
        target.x+=shoe(k,w).x;
        Vec span=limited(sub(target,s->foot[!k]),.21f*w+.39f*h);
        float side=k?1.f:-1.f;
        span.x=side*clamp(side*span.x,.17f*w,.21f*w+.38f*h);
        s->to=mixV(s->to,add(s->foot[!k],span),.19f);
    }
    s->foot[k]=mixV(s->from,s->to,smooth(u));
    s->foot[k].z=.081f*h*16*u*u*(1-u)*(1-u);
    if(u>=1){
        s->foot[k]=s->to;s->moving=-1;s->steps++;
        s->settle=0;s->landed=k;
        s->mark=sub(s->to,shoe(k,w));
    }
}
static void feedback(Posture *s,Sense sense,Vec escape,float gain){
    LinkSystem *b=&s->body;
    float w=b->breadth;
    Vec demand=add(mul(sense.offset,1.92f),mul(sense.speed,.54f));
    demand=add(demand,mul(vec(sense.tilt.y,-sense.tilt.x,0),.074f));
    s->ankle=mixV(s->ankle,add(s->mark,mul(demand,gain)),dt/(.024f+dt));
    float strength=gain*clamp((magnitude(escape)/w-.012f)*4.3f+.72f*magnitude(sense.tilt),0,1);
    float lag=strength>s->activity?.038f:.18f;
    s->activity+=(strength-s->activity)*dt/(dt+lag);
    b->prepare=.54f*s->activity;
    for(int k=0;k<2;k++){
        float side=k?1.f:-1.f;
        b->guard[k]=s->activity*clamp(.82f+side*1.34f*escape.x+.36f*escape.y,.32f,1);
    }
}
// Project the requested pressure point onto the soles that are on
// the ground. Heel and toe limits are different, as on the film shoe.
static Vec support(const Posture *s,Vec request,float share[2]){
    float w=s->body.breadth;
    Vec line=sub(s->foot[1],s->foot[0]);
    float right=clamp(dot(line,sub(request,s->foot[0]))/clamp(dot(line,line),.001f,3),0,1);
    if(s->moving>=0){
        float unload=smooth(1+s->flight/(5*dt));
        right=unload==1?(float)!s->moving:right+unload*((float)!s->moving-right);
    }else if(s->steps){
        float old=(float)!s->landed;
        right=old+smooth(s->settle/(7*dt))*(right-old);
    }
    share[0]=1-right;share[1]=right;
    Vec base=mixV(s->foot[0],s->foot[1],right);
    Vec d=sub(request,base);
    return add(base,vec(clamp(d.x,-.043f*w,.043f*w),clamp(d.y,-.060f*w,.159f*w),0));
}
static void contact(Posture *s,BalanceFrame *f,StanceDrive *drive,Sense sensed){
    LinkSystem *b=&s->body;
    float h=b->stature,w=b->breadth,m=s->mass,z=s->position.z;
    float share[2];
    Vec cop=support(s,s->ankle,share);
    float lengthDrop=0,extension=0,ankle=0;
    for(int k=0;k<2;k++){
        Vec hip=add(s->position,vec((k?1:-1)*.084f*w,0,0));
        Vec span=flat(sub(hip,s->foot[k]));
        float reach=clamp((dot(span,span)-.003f)/(1.71f*h),0,.17f*h);
        if(reach>lengthDrop)lengthDrop=reach;
        float load=share[k],lift=s->foot[k].z/(.081f*h);
        const float *moment=b->field.bank[k].moment;
        extension+=load*clamp(-moment[KNEE_FLEX]/(65*w*w),0,1);
        ankle-=load*moment[ANKLE_FLEX];
        float bend=clamp((.994f*h-z+s->foot[k].z-reach)*6/h,0,.78f);
        b->rate[k]=clamp((bend-b->flexion[k])/dt,-6,6);
        b->flexion[k]=bend;b->load[k]=load;
        drive->extend[k]=load*clamp(.12f+.87f*s->activity+.6f*bend,0,1);
        drive->ankle[k]=load*clamp((cop.y-s->foot[k].y)/(.105f*w),-1,1);
        drive->swing[k]=lift;
        f->drive[k]=drive->extend[k];f->lift[k]=lift;
    }
    // Extensor torque contributes to support, with passive compression
    // and damping. There is no reset of position or velocity at landing.
    float rest=.994f*h-lengthDrop-.068f*h*s->activity;
    float normal=m*clamp(9.81f+265*(rest-z)-27*s->speed.z+2.4f*(extension-.04f),0,22);
    float torqueScale=m*h/72;
    Vec spin=linkSpin(b);
    Vec restoring=add(mul(spin,-9.2f),mul(add(b->angle[HIP_RING],sensed.tilt),-69*torqueScale));
    restoring=limited(flat(restoring),104*torqueScale);
    // Invert the two horizontal components of r x F, then impose the
    // friction cone. Any residual moment goes into the rotating links.
    Vec force=mul(flat(sub(s->position,cop)),normal);
    force.x-=restoring.y;
    force.y+=restoring.x-.21f*ankle;
    force=limited(mul(force,1/clamp(z,.4f,1.5f)),.72f*normal);
    force.z=normal;
    float yaw=clamp(-11*spin.z-48*torqueScale*b->angle[HIP_RING].z,-.024f*normal,.024f*normal);
    Vec origin=mixV(s->foot[0],s->foot[1],share[1]);
    Vec offset=sub(cop,origin);
    for(int k=0;k<2;k++){
        Vec lever=sub(add(s->foot[k],offset),s->position);
        drive->moment[k]=cross(lever,mul(force,share[k]));
        drive->moment[k].z+=share[k]*yaw;
        f->load[k]=normal*share[k];
    }
    f->force=force;f->pressure=cop;
}
static void advance(Posture *s,BalanceFrame *f,Vec push,float gain){
    LinkSystem *b=&s->body;
    Sense *recent=&s->delay[b->cursor],sense=*recent;
    *recent=(Sense){flat(s->position),flat(s->speed),b->angle[THORAX],linkSpin(b)};
    sense.offset=sub(sense.offset,s->mark);
    Vec escape=capture(sense,s->position.z,s->mass);
    feedback(s,sense,escape,gain);
    if(gain)foothold(s,escape,sense.speed);
    StanceDrive drive={0};
    contact(s,f,&drive,sense);
    Vec hit=cross(vec(0,0,.33f*b->stature),push);
    applyMoment(b,THORAX,mul(hit,dt));
    stepSupported(b,&drive,dt);
    Vec net=add(f->force,push);
    net.z-=s->mass*9.81f;
    s->speed=add(s->speed,mul(net,dt/s->mass));
    s->position=add(s->position,mul(s->speed,dt));
    f->com=s->position;f->velocity=s->speed;f->mass=s->mass;f->push=push;
    f->spin=linkSpin(b);f->torque=add(hit,add(drive.moment[0],drive.moment[1]));
    f->trunk=b->angle[THORAX];f->hip=b->angle[HIP_RING];f->head=b->angle[NECK];
    f->response=s->activity;f->steps=s->steps;
    for(int k=0;k<2;k++){
        f->foot[k]=s->foot[k];f->arm[k]=b->angle[SHOULDER_L+k];f->elbow[k]=b->angle[ELBOW_L+k];
        const Motor *arm=b->muscle+SHOULDER_L+k,*elbow=b->muscle+ELBOW_L+k;
        f->recruit[k]=vec(arm->positive.x-arm->negative.x,arm->negative.y-arm->positive.y,
            elbow->positive.x-elbow->negative.x);
    }
    f->field=b->field;
}

// A short raised-cosine pulse is the entire external instruction.
// Scale impulse by mass so the three operator settings describe the
// same incoming delta-v for actors of different sizes.
static Vec disturbance(int direction,int level,float mass,int tick){
    enum { START=BALANCE_HZ/2, LENGTH=32 };
    if(tick<=START||tick>=START+LENGTH)return vec(0,0,0);
    static const Vec axis[]={{0,1,0},{0,-1,0},{-1,0,0},{1,0,0}};
    static const float speed[]={0,.106f,.265f,.398f};
    float pulse=1-cosine((2*PI/LENGTH)*(tick-START));
    return mul(axis[direction],speed[level]*mass*pulse/(dt*LENGTH));
}
typedef struct {
    float width,height;
    int direction,level;
    BalanceFrame sample[BALANCE_TICKS+1];
} Trial;
static Trial replay[3];
static int nextSlot;
const BalanceFrame *balanceFrame(int direction,int level,float width,float height,int tick){
    if((U32)direction>=DROP_DIRECTIONS||level<1||level>3||!(width>0&&height>0))return NULL;
    tick=minI(maxI(tick,0),BALANCE_TICKS);
    for(int k=0;k<COUNT(replay);k++){
        Trial *t=replay+k;
        if(t->width==width&&t->height==height&&t->direction==direction&&t->level==level)return &t->sample[tick];
    }
    Trial *t=&replay[nextSlot];
    nextSlot=(nextSlot+1)%COUNT(replay);
    t->width=width;t->height=height;t->level=level;t->direction=direction;
    Posture *s=allocate(sizeof *s);
    standing(s,width,height);
    for(int i=-BALANCE_HZ/2;i<=BALANCE_TICKS;i++)
        advance(s,t->sample+maxI(i,0),disturbance(direction,level,s->mass,i),1);
    release(s);
    return t->sample+tick;
}
const BalanceFrame *balanceAt(const Beat *beat,const Route *route,int frame,int fps,float width,float height){
    int tick=((frame-beat->first)*BALANCE_HZ+fps/2)/fps;
    return balanceFrame(route->drop.direction,route->drop.level,width,height,tick);
}
static BOOL checkTrial(const BalanceFrame *a,int level,float w,float h){
    const BalanceFrame *end=a+BALANCE_TICKS;
    Vec mid=mixV(end->foot[0],end->foot[1],.5f);
    if(!(magnitude(end->velocity)<.015f&&end->response<.05f&&
        magnitude(sub(flat(end->com),mid))<.009f&&magnitude(mid)<.60f))return FALSE;
    if(level==1?(end->steps!=0):(end->steps<2||end->steps>4))return FALSE;
    float response=0;
    for(int i=1;i<=BALANCE_TICKS;i++){
        const BalanceFrame *f=a+i,*prev=f-1;
        Vec force=add(f->force,f->push);
        force.z-=9.81f*f->mass;
        Vec dv=mul(sub(f->velocity,prev->velocity),f->mass);
        Vec dp=sub(f->com,prev->com),spin=sub(f->spin,prev->spin);
        Vec moment=add(cross(sub(f->pressure,prev->com),f->force),cross(vec(0,0,.33f*h),f->push));
        if(!(magnitude(sub(dv,mul(force,dt)))<.0001f&&magnitude(sub(dp,mul(f->velocity,dt)))<.000001f&&
             magnitude(sub(spin,mul(f->torque,dt)))<.0001f&&magnitude(flat(sub(moment,f->torque)))<.001f&&
             magnitude(sub(moment,f->torque))<.0241f*f->force.z+.001f&&magnitude(f->trunk)<.46f))return FALSE;
        float n=f->force.z;
        if(!(n>0&&magnitude(flat(f->force))<=.7201f*n&&
            magnitude(vec(n-f->load[0]-f->load[1],0,0))<.001f))return FALSE;
        Vec base=mixV(f->foot[0],f->foot[1],f->load[1]/n);
        Vec pad=mul(sub(f->pressure,base),1/w);
        if(!(pad.x>=-.0431f&&pad.x<=.0431f&&pad.y>=-.0601f&&pad.y<=.1591f))return FALSE;
        for(int k=0;k<2;k++){
            if(f->load[k]<0||f->foot[k].z<0||(f->foot[k].z>0&&f->load[k]>0))return FALSE;
            if(f->load[k]&&prev->load[k]&&magnitude(sub(f->foot[k],prev->foot[k]))>.000001f)return FALSE;
        }
        if(response<f->response)response=f->response;
    }
    return response>.09f;
}
static BOOL removeFeedback(void){
    // Same shove and angular reflexes, no corrective centre-of-pressure
    // command or stepping. The passive twin must lose its base of support.
    Posture *s=allocate(sizeof *s);
    BalanceFrame f;
    standing(s,1,1);
    for(int i=-BALANCE_HZ/2;i<=BALANCE_HZ*3/2;i++)
        advance(s,&f,disturbance(DROP_FRONT,3,s->mass,i),0);
    release(s);
    const BalanceFrame *active=balanceFrame(DROP_FRONT,3,1,1,BALANCE_HZ*3/2);
    return f.steps==0&&f.com.y>.54f&&magnitude(f.velocity)>2*magnitude(active->velocity);
}
BOOL forwardTests(void){
    if(!removeFeedback()||balanceFrame(4,2,1,1,0)||balanceFrame(1,0,1,1,0))return FALSE;
    int trials=0;
    for(int k=0;k<7;k++)for(int j=0;j<7;j++){
        float w=.768f+k*.064f,h=(150+j*(55.f/6))/180.f;
        for(int d=0;d<DROP_DIRECTIONS;d++)for(int l=1;l<=3;l++){
            const BalanceFrame *a=balanceFrame(d,l,w,h,0);
            if(!checkTrial(a,l,w,h)){
                WCHAR msg[90];
                wsprintfW(msg,L"Forward failed at width %d height %d direction %d level %d\r\n",k,j,d,l);
                logLine(msg);return FALSE;
            }
            trials++;
        }
    }
    // A future perturbation must not leak into an earlier command.
    const BalanceFrame *a=balanceFrame(DROP_LEFT,3,1,1,0),*b=balanceFrame(DROP_RIGHT,1,1,1,0);
    for(int j=0;j<=BALANCE_HZ/2+REFLEX_TICKS;j++)
        if(a[j].response!=b[j].response||a[j].steps||b[j].steps)return FALSE;
    int probe=BALANCE_HZ*3/4;
    U32 stamp=digest(a+probe,sizeof *a);
    for(int i=1;i<=3;i++)balanceFrame(DROP_BACK,i,1,1,probe);
    if(digest(balanceFrame(DROP_LEFT,3,1,1,probe),sizeof *a)!=stamp)return FALSE;
    WCHAR msg[128];
    wsprintfW(msg,L"Forward %d trials, support, linear and angular impulse, latency and replay PASS\r\n",trials);
    logLine(msg);
    return TRUE;
}
