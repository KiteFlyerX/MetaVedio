#include "walk.h"
#include "posture.h"

// One continuous integration from the first weight shift to the last
// double support. Record the contact goals, material and external cues.
enum { WALK_LIMIT=BALANCE_HZ*48, PREPARE=96, FINISH=358, LOOK_TICKS=288, PULSE_TICKS=32 };
static const float dt=1.f/BALANCE_HZ;
static float length(Vec a){return root(dot(a,a));}
static Vec flat(Vec a){a.z=0;return a;}
static float absolute(float a){return a<0?-a:a;}
static Vec cap(Vec a,float max){
    float n=length(a);
    return n>max?mul(a,max/n):a;
}
static float smooth(float t){t=clamp(t,0,1);return t*t*(3-2*t);}
typedef struct {
    Vec target;
    float angle,apex,push,strike;
    int k,begin,lift,land,wet,wait;
} Step;
typedef struct {
    Vec pivot,reference,velocity;
    float right,phase,travel,pitch[2];
    float slow,transfer[2],swing[2],corner;
    int step;
} Preview;
typedef struct {
    WalkPlan plan;
    WalkFrame frame[WALK_LIMIT+1];
} Playback;
static Playback cache[2];
static int nextSlot;

static int schedule(const WalkPlan *p,Step *steps){
    float w=walkWidth(p),h=walkHeight(p);
    Vec foot[2]={walkFoot(0,w),walkFoot(1,w)};
    int wet[2]={p->initialWet&1,p->initialWet&2};
    // Swing acceleration is force-limited. Allow a longer flight when
    // the selected cadence exceeds the leg's strength-to-mass reserve.
    float demand=bodyMass(p->physique,w,h)/(72*w*w*h*relativeLevel(p->physique.strength));
    float duration=1/relativeLevel(p->physique.cadence);
    float feasible=root(.74f*demand);
    if(feasible>duration)duration=feasible;
    int tick=PREPARE;
    for(int i=0;i<p->count;i++){
        int k=p->lead^(i&1);
        Landing goal=p->goal[i];
        Vec a=landingPoint(goal);
        float run=length(flat(sub(a,foot[k])));
        float rise=absolute(a.z-foot[k].z);
        wet[k]=goal.surface&WET_SHOE;
        BOOL slick=wet[0]||wet[1]||(i&&p->goal[i-1].surface&WET_SHOE);
        int shift=slick?83:i==0?48:rise>.012f?42:27;
        int wait=p->pause[i]*(BALANCE_HZ/4);
        if(wait)shift=maxI(shift,56)+wait;
        int flight=(int)(BALANCE_HZ*(.247f*root(h)+.135f*run+(slick?.063f:0)+.68f*rise)*duration);
        if(steps){
            float high=a.z>foot[k].z?a.z:foot[k].z;
            float apex=high+.002f*(goal.surface&127)+h*(slick?.044f:.064f);
            float angle=2.f*goal.heading;
            float forward=turn(sub(a,foot[k]),-angle).y;
            float reach=smooth(forward/(.66f*h))*(slick?.48f:1);
            float push=-.243f*reach*(i?1:.52f);
            float strike=.142f*reach*(rise>.04f?.56f:1);
            steps[i]=(Step){a,angle,apex,push,strike,k,tick,tick+shift,tick+shift+flight,slick,wait};
        }
        foot[k]=a;
        tick+=shift+flight;
    }
    return tick+FINISH;
}
int walkTicks(const WalkPlan *p){
    if(p->count<2||p->count>WALK_STEPS||p->lead>1||p->initialWet>3||p->appearance>1||
       p->interrupted>1||!validPhysique(p->physique)||p->initialLoss[0]>3800||p->initialLoss[1]>3800||
       (p->fps!=24&&p->fps!=25&&p->fps!=30)||(p->height&&(p->height<150||p->height>205))||
       (p->build&&(p->build<80||p->build>120)))return 0;
    for(int j=0;j<WALK_STEPS;j++)if(p->pause[j]&&(p->pause[j]>15||j>=p->count))return 0;
    int ticks=schedule(p,NULL);
    for(int i=0;i<COUNT(p->pushes);i++){
        WalkPush v=p->pushes[i];
        if(!v.level){
            if(v.tick||v.direction)return 0;
            continue;
        }
        if(v.level>6||v.direction>3||v.tick+PULSE_TICKS+BALANCE_HZ>ticks||
           (i&&(!p->pushes[i-1].level||v.tick<p->pushes[i-1].tick+PULSE_TICKS)))return 0;
    }
    return ticks<=WALK_LIMIT?ticks:0;
}
int committedSteps(const WalkPlan *p,int frame){
    Step steps[WALK_STEPS];
    if(!walkTicks(p)||frame<0)return 0;
    schedule(p,steps);
    int cutoff=(frame*BALANCE_HZ+p->fps/2)/p->fps+LOOK_TICKS;
    for(int i=0;i<p->count;i++)if(steps[i].begin>cutoff)return i;
    return p->count;
}
int walkStepStart(const WalkPlan *p,int step){
    Step steps[WALK_STEPS];
    if(!walkTicks(p)||(U32)step>=p->count)return -1;
    schedule(p,steps);
    return steps[step].begin;
}

static float rocker(float y,float pitch,float width){
    float heel=smooth(pitch/.095f),toe=smooth(-pitch/.168f);
    float flatY=clamp(y/width,-.061f,.155f);
    return width*(flatY*(1-heel-toe)-.064f*heel+.194f*toe);
}
// Preview the centre of pressure under alternate, fixed support shoes.
// Filtering backwards predicts the divergent component of mass motion.
// The forward pass supplies a bounded tracking reference, never a pose.
static void anticipate(const WalkPlan *p,Step *steps,Preview *ref,int count){
    float w=walkWidth(p),h=walkHeight(p);
    Vec foot[2]={walkFoot(0,w),walkFoot(1,w)};
    float yaw[2]={0};
    int j=0;
    for(int t=0;t<=count;t++){
        Preview *q=ref+t;
        if(j<p->count&&t>=steps[j].land){
            Step *last=steps+j++;
            foot[last->k]=last->target;
            yaw[last->k]=last->angle;
        }
        float right=.5f,u=0,roll=0,travel=1;
        q->step=-1;
        if(j){
            const Step *land=steps+j-1;
            q->pitch[land->k]=land->strike*(1-smooth((t-land->land)/(land->wet?44.f:28.f)));
        }
        if(t>=PREPARE&&j<p->count){
            Step *s=steps+j;
            u=clamp((float)(t-s->lift)/(s->land-s->lift),0,1);
            int resume=s->begin+s->wait;
            float shift=smooth((float)(t-resume)/(s->lift-resume));
            q->pitch[s->k]=s->push*shift*(1-smooth(u/.43f))+s->strike*smooth((u-.58f)/.42f);
            float old=j?(float)s->k:.5f;
            if(s->wait){
                float stop=smooth((t-s->begin)/56.f);
                old+=(.5f-old)*stop;
                travel=1-stop*(1-smooth((t-resume)/84.f));
            }
            right=old+((float)!s->k-old)*shift;
            q->step=j;
            roll=w*(s->wet?.044f:.052f)*shift*(2*u-1);
        }else if(j==p->count){
            right=.5f+(.5f-steps[j-1].k)*(1-smooth((float)(t-steps[j-1].land)/(steps[j-1].wet?90:52)));
        }
        q->right=right;q->phase=u;
        float medial=q->step>=0&&steps[j].wet?(.5f-right)*w*.047f:0;
        Vec pad[2];
        for(int k=0;k<2;k++)
            pad[k]=add(foot[k],turn(vec(medial,rocker(roll,q->pitch[k],w),0),yaw[k]));
        q->pivot=mixV(pad[0],pad[1],right);
        q->travel=travel*smooth((t-24.f)/122)*smooth((count-t-124.f)/118);
        // Feedforward preparation for the next contact or a planned halt.
        // Only inspect events inside the same horizon as the mass preview.
        for(int n=j;n<p->count&&steps[n].begin<=t+LOOK_TICKS;n++){
            const Step *next=steps+n;
            int k=next->k;
            int until=next->land-t;
            if(until<42)q->transfer[k]=smooth((42-until)/42.f);
            int lift=next->lift-t;
            if(lift>=0&&lift<36)q->swing[k]=smooth((36-lift)/36.f);
            int stop=next->wait?next->begin:next->land;
            if((next->wait||n==p->count-1)&&stop>=t&&stop-t<184)
                q->slow=smooth(1-(stop-t)/184.f);
            if(until<174)q->corner+=smooth(1-until/174.f)*walkAngle(next->angle-yaw[k])*DEG;
        }
        if(j==p->count)q->slow=1-smooth((t-steps[j-1].land)/104.f);
        else if(steps[j].wait&&t>steps[j].begin)
            q->slow=1-smooth((t-steps[j].begin)/104.f);
    }
    float omega=root(9.81f/(.97f*h));
    float mix=dt*omega/(1+dt*omega);
    // Bounded preview. A change after the commitment horizon must not
    // alter the estimated state or muscle history of an already seen tick.
    for(int i=0;i<=count;i++){
        int end=minI(count,i+LOOK_TICKS);
        Vec xi=flat(ref[end].pivot);
        for(int t=end-1;t>=i;t--)xi=mixV(xi,flat(ref[t].pivot),mix);
        ref[i].reference=xi;
    }
    Vec x={0};
    for(int i=0;i<=count;i++){
        Vec v=mul(sub(ref[i].reference,x),omega);
        ref[i].reference=x;ref[i].velocity=v;
        x=add(x,mul(v,dt));
    }
}

typedef struct {
    float normal,shear,heel,toe; // body weights, traction fraction, heel/toe body weights
} SoleSense;
typedef struct {
    SoleSense sole[2];
    Vec unexpected; // change in velocity unexplained by foot reaction
} Afferent;
typedef struct {
    Posture state;
    Vec start;
    float yaw[2],initialYaw,wet[2];
    Vec error[REFLEX_TICKS],rate[REFLEX_TICKS];
    Synergy pool[2];
    float fatigue[2],driveRate,locomotion;
    Afferent delay[REFLEX_TICKS];
    SoleSense sensed[2];
    Vec shock,escape,placement;
    float startle;
} Walker;
// The controller only reads delayed load cells and inertial residuals.
// Contact forces themselves act immediately, including during latency.
static void sense(Walker *a,WalkFrame *f){
    Afferent *past=a->delay+a->state.body.cursor;
    a->shock=add(mul(a->shock,1-dt/.26f),past->unexpected);
    float guard=smooth((length(a->shock)-.012f)/.16f);
    a->startle+=(guard-a->startle)*dt/(dt+(guard>a->startle?.025f:.31f));
    f->startle=a->startle;
    for(int k=0;k<2;k++){
        SoleSense *s=a->sensed+k,q=past->sole[k];
        float w=dt/(dt+.022f);
        s->normal+=(q.normal-s->normal)*w;
        s->heel+=(q.heel-s->heel)*w;
        s->toe+=(q.toe-s->toe)*w;
        s->shear+=(q.shear-s->shear)*w;
        f->bearing[k]=s->normal;
        f->slipRisk[k]=smooth((s->shear-.64f)/.36f);
    }
}
static float recruit(float current,float target){
    float tau=target>current?.038f:.105f;
    return current+(clamp(target,0,1)-current)*dt/(tau+dt);
}
static Synergy groups(Walker *a,const Preview *q,int k,float load,float swing,float flex,float speed,float risk){
    Synergy *g=a->pool+k;
    float side=k?1.f:-1.f;
    float arrival=q->transfer[k]*(1-load);
    const SoleSense *feel=a->sensed+k;
    float extra=clamp(feel->normal-load,0,.64f);
    float traction=smooth((feel->shear-.64f)/.36f);
    float support=load+.69f*arrival+.27f*extra;
    float leaving=clamp(-q->pitch[k]*5,0,1);
    float brake=q->slow*clamp(speed*1.35f,0,1);
    g->support=recruit(g->support,support*(.21f+.54f*flex+.25f*q->travel));
    g->propel=recruit(g->propel,(load*leaving+.38f*q->swing[k]+.14f*load*feel->toe)*
        (1-brake)*(1-.58f*traction));
    g->clear=recruit(g->clear,swing+.34f*q->swing[k]);
    g->brake=recruit(g->brake,brake*(support+.25f*arrival)+.20f*feel->heel*q->travel+
        .35f*load*(traction+a->startle));
    float outer=clamp(side*q->corner,0,1)*speed;
    g->stabilize=recruit(g->stabilize,support*(risk+.63f*outer+.19f*absolute(2*load-1)+
        .42f*traction+.33f*a->startle)+.31f*extra);
    // Separate work histories let a rested side recover recruitable force.
    float work=g->support*g->support+g->propel*g->propel+.48f*g->clear*g->clear+
        g->brake*g->brake+.43f*g->stabilize*g->stabilize;
    float loss=a->fatigue[k];
    float endurance=a->state.body.endurance;
    a->fatigue[k]=clamp(loss+dt*(.036f*work*(1-loss)/endurance-.18f*endurance*(1-clamp(work,0,1))*loss),0,.38f);
    float capacity=1-a->fatigue[k];
    return (Synergy){capacity*g->support,capacity*g->propel,capacity*g->clear,
        capacity*g->brake,capacity*g->stabilize};
}
// Apply a finite force to the swinging leg. A raised edge needs the
// toe up before crossing, and the heel above the edge on the way down.
static void transfer(Walker *a,const Step *step,int t,BOOL freeLanding){
    Posture *s=&a->state;
    LinkSystem *b=&s->body;
    int k=step->k;
    if(t==step->lift){
        a->start=s->foot[k];a->initialYaw=a->yaw[k];s->swingVelocity=vec(0,0,0);
        a->placement=vec(0,0,0);
    }
    if(t<=step->lift)return;
    float u=(float)(t-step->lift)/(step->land-step->lift);
    BOOL edge=absolute(step->target.z-a->start.z)>.01f||step->apex-a->start.z>.09f;
    float along=edge?clamp((u-.24f)/.52f,0,1):u;
    float time=clamp((step->land-t+1)*dt,.016f,1);
    float runTime=edge?clamp(time-.24f*(step->land-step->lift)*dt,.016f,1):time;
    Vec v=s->swingVelocity,foot=s->foot[k];
    Vec target=edge&&u<.24f?a->start:step->target;
    // Steer the free shoe, never the supporting one. Freeze its goal
    // before touchdown, reserve the closing pair for the director's mark.
    if(freeLanding&&!edge&&!step->wet){
        if(u<.72f&&a->startle>.001f){
            Vec drift=turn(a->escape,-step->angle),kick=turn(a->shock,-step->angle);
            float side=k?1.f:-1.f;
            Vec line=turn(sub(step->target,s->foot[!k]),-step->angle);
            // More room to brake over the forefoot than over the heel.
            Vec local={0};
            float forward=clamp(.16f*drift.y+.035f*kick.y,0,.078f*b->stature);
            local.y=clamp(.86f*drift.y+.12f*kick.y,-.22f*b->stature,forward);
            float space=smooth((line.y-.25f)/.22f);
            float inward=clamp(side*line.x-(.129f-.065f*space)*b->breadth,0,.12f);
            local.x=side*clamp(side*(.75f*drift.x+.12f*kick.x),-inward,.22f*b->stature);
            float blend=(1-smooth((u-.47f)/.25f))*dt/(.037f+dt);
            a->placement=mixV(a->placement,turn(local,step->angle),blend);
        }
        target=add(target,a->placement);
    }
    Vec acc=sub(mul(sub(target,foot),6/(runTime*runTime)),mul(v,4/runTime));
    float up=edge?.29f:.44f;
    float z=a->start.z+(step->apex-a->start.z)*smooth(u/up)
        +(step->target.z-step->apex)*smooth((u-(1-up))/up);
    float f=clamp(u/up,0,1),g=clamp((u-1+up)/up,0,1);
    float span=(step->land-step->lift)*dt*up;
    float vz=6*((step->apex-a->start.z)*f*(1-f)+(step->target.z-step->apex)*g*(1-g))/span;
    acc.z=2200*(z-foot.z)+86*(vz-v.z);
    if(u>.80f)acc.z=6*(step->target.z-foot.z)/(time*time)-(4*v.z-.40f)/time;
    const float *torque=b->field.bank[k].moment;
    float h=b->stature,mass=.022f*s->mass,w=b->breadth;
    Vec assist=vec(-b->muscle[FEMUR_L+k].torque.y,torque[HIP_FLEX],torque[KNEE_FLEX]-.2f*torque[ANKLE_FLEX]);
    Vec force=add(mul(add(acc,vec(0,0,9.81f)),mass),turn(mul(assist,.24f/h),a->yaw[k]));
    force=cap(force,205*w*w*b->strength*(1-.46f*a->fatigue[k]));
    Vec spin=mul(cross(vec(0,0,-.75f*h),force),.16f*dt);
    b->momentum[FEMUR_L+k]=add(b->momentum[FEMUR_L+k],spin);
    b->momentum[HIP_RING]=sub(b->momentum[HIP_RING],spin);
    v=add(v,mul(force,dt/mass));v.z-=9.81f*dt;
    foot=add(foot,mul(v,dt));
    a->yaw[k]=a->initialYaw+walkAngle(step->angle-a->initialYaw)*smooth(along);
    // Unilateral floor constraint. Horizontal placement remains dynamic.
    float floor=u<.5f?a->start.z:step->target.z;
    if(foot.z<floor){foot.z=floor;if(v.z<0)v.z=0;}
    s->foot[k]=foot;s->swingVelocity=v;
    if(t==step->land){
        s->impact=.066f*s->mass*clamp(-v.z,0,1);
        s->foot[k].z=step->target.z;
        s->steps++;
    }
}

// Acceleration is requested from the preview, then limited by actual
// contact material. The corresponding pressure must fit inside each
// planted shoe. Unachievable moments therefore rotate the body.
static void drive(Walker *a,WalkFrame *frame,const Preview *q,const Step *steps,float prediction,Vec impact){
    Posture *s=&a->state;
    LinkSystem *b=&s->body;
    float w=b->breadth,h=b->stature,m=s->mass;
    StanceDrive drive={0};
    BalanceFrame *f=&frame->body;
    float weight[2]={1-q->right,q->right};
    float mu[2]={a->wet[0]?.058f:.72f,a->wet[1]?.058f:.72f};
    float traction=weight[0]*mu[0]+weight[1]*mu[1];
    float yaw=a->yaw[0]+.5f*walkAngle(a->yaw[1]-a->yaw[0]);
    // Arm swing and trunk tone spool up with the body, then release over
    // several frames after push-off stops. A swing in progress still
    // needs recruitment even if the mass centre is almost stationary.
    float speed=length(flat(s->speed));
    float intent=q->travel*(.68f+.32f*smooth(speed/.59f));
    float omega=intent>a->locomotion?24.f:17.f;
    a->driveRate=(a->driveRate+dt*omega*omega*(intent-a->locomotion))/(1+2*dt*omega);
    a->locomotion=clamp(a->locomotion+dt*a->driveRate,0,1);
    drive.heading=yaw;
    drive.travel=a->locomotion;
    Vec origin=mixV(s->foot[0],s->foot[1],q->right);
    float depth=s->position.z-origin.z;
    int cursor=b->cursor;
    sense(a,frame);
    frame->placement=a->placement;
    Afferent *record=a->delay+cursor;
    Vec error=a->error[cursor],rate=a->rate[cursor];
    a->error[cursor]=flat(sub(q->reference,s->position));
    a->rate[cursor]=flat(sub(q->velocity,s->speed));
    // Extrapolate the divergent error through reflex latency and another
    // 140 ms of body response. Include spin about the moving support.
    Vec spin=linkSpin(b);
    float depthSafe=clamp(depth,.60f,1.30f);
    float horizon=root(depthSafe/9.81f);
    Vec equivalent=mul(vec(spin.y,-spin.x,0),1/(m*depthSafe));
    Vec missed=add(error,mul(sub(rate,equivalent),horizon));
    float ratio=(REFLEX_TICKS*dt+.14f)/horizon;
    Vec projected=mul(missed,1+ratio*(1+.5f*ratio));
    a->escape=mul(projected,-1);
    frame->captureError=length(projected);
    float risk=smooth(frame->captureError/.085f);
    frame->correction=cap(mul(projected,prediction*2.7f*risk),.36f*traction);
    Vec feedback=add(add(mul(error,19),mul(rate,6.8f)),frame->correction);
    Vec effort=add(a->error[cursor],mul(a->rate[cursor],.26f));
    float response=clamp(3.4f*length(effort)+.48f*a->startle,0,1);
    s->activity+=(response-s->activity)*dt/(.048f+dt);
    b->prepare=.20f*drive.travel+.43f*s->activity;
    float drop=0,ext=0,ankle=0;
    Vec stride=turn(flat(sub(s->foot[0],s->foot[1])),-yaw);
    for(int k=0;k<2;k++){
        float side=k?1.f:-1.f,load=weight[k],lift=0;
        if(q->step>=0&&steps[q->step].k==k){
            float u=q->phase;
            lift=4*u*(1-u);
        }
        Vec hip=add(s->position,turn(vec(side*.084f*w,0,0),yaw));
        Vec reach=sub(hip,s->foot[k]);
        float span=dot(flat(reach),flat(reach));
        float crouch=clamp((span-.005f)/(1.76f*h),0,.125f*h);
        drop+=load*crouch;
        float flex=clamp((.994f*h-reach.z-crouch)*6/h+.20f*lift,0,.92f);
        b->rate[k]=clamp((flex-b->flexion[k])/dt,-7,7);
        b->flexion[k]=flex;b->load[k]=load;
        float amplify=clamp(load*(.22f+.78f*flex+.34f*q->travel),0,1);
        drive.pool[k]=groups(a,q,k,load,lift,flex,speed,risk);
        frame->pool[k]=drive.pool[k];frame->fatigue[k]=a->fatigue[k];
        drive.extend[k]=amplify*(1-a->fatigue[k]);drive.swing[k]=lift;
        drive.ankle[k]=load*clamp(turn(sub(q->pivot,origin),-yaw).y/.065f,-1,1);
        b->stride[k]=side*clamp((stride.y+.09f)*.86f,-.64f,.64f)*drive.travel;
        float ipsilateral=clamp(side*turn(a->shock,-yaw).x*4,-1,1);
        b->guard[k]=clamp(.36f*s->activity+a->startle*(.54f+.28f*ipsilateral),0,1);
        const float *moment=b->field.bank[k].moment;
        ext+=load*clamp(-moment[KNEE_FLEX]/(55*w*w),0,1);
        ankle-=load*moment[ANKLE_FLEX];
        f->lift[k]=lift;
        frame->yaw[k]=a->yaw[k];
        float pitch=q->pitch[k]+lift*clamp(-.037f*s->swingVelocity.z+.0007f*moment[ANKLE_FLEX],-.065f,.065f);
        f->pitch[k]=pitch;
        // Estimate the flexion measured along the loaded leg. The two
        // equal links close on the ankle, so knee bend changes both hip
        // and ankle excursion. The next motor tick reads these tensions.
        Vec ankleOffset=add(rollOffset(pitch,a->yaw[k],w,h),
            turn(vec(0,-.092f*sine(pitch),.092f*h*cosine(pitch)),a->yaw[k]));
        Vec line=turn(sub(reach,ankleOffset),-yaw);
        line.z/=h;
        float half=2*root(clamp((.91f-length(line))/1.82f,0,.33f));
        float fore=clamp(-line.y/clamp(length(line),.32f,1),-.85f,.85f);
        fore*=1+.20f*fore*fore;
        drive.gaitAngles[k]=vec(fore+half,2*half,pitch-fore+half);
    }
    float goal=origin.z+.993f*h-.026f*h*q->travel-drop-.028f*h*s->activity;
    float heel=s->impact/(.038f+dt);s->impact-=dt*heel;
    float n=m*clamp(9.81f+245*(goal-s->position.z)-28*s->speed.z+1.7f*(ext-.18f),3.6f,18)+heel;
    Vec command=add(mul(flat(sub(q->reference,q->pivot)),9.81f/(.97f*h)),feedback);
    Vec push=turn(vec(0,.22f*ankle/h,0),yaw);
    Vec force=cap(add(mul(command,m),push),n*traction);
    Vec torque=add(mul(spin,-11),mul(add(b->angle[THORAX],b->angle[HIP_RING]),-76*m*h/72));
    Vec offset=add(flat(sub(s->position,origin)),mul(sub(vec(-torque.y,torque.x,0),mul(force,depth)),1/n));
    if(weight[0]>0&&weight[1]>0&&mu[0]==mu[1]){
        Vec line=flat(sub(s->foot[1],s->foot[0]));
        float room=1.64f*weight[0]*weight[1];
        float change=clamp(dot(line,offset)/clamp(dot(line,line),.001f,5),-room,room);
        change=clamp(change,-weight[1],weight[0]);
        weight[1]+=change;weight[0]-=change;
        offset=sub(offset,mul(line,change));
    }
    Vec cop={0},sum={0},total={0},point[2],shoe[2];
    for(int k=0;k<2;k++){
        Vec local=turn(offset,-a->yaw[k]);
        local.x=clamp(local.x,-.041f*w,.041f*w);local.y=rocker(local.y,f->pitch[k],w);
        shoe[k]=local;
        point[k]=add(s->foot[k],turn(local,a->yaw[k]));
        cop=add(cop,mul(point[k],weight[k]));
    }
    // At a pressure limit the requested braking force can topple the
    // trunk. Trade some tracking acceleration for a feasible moment
    // about the actual contact patch until the free leg takes weight.
    float protect=smooth((length(flat(spin))/(m*h)+.62f*length(flat(b->angle[THORAX]))-.051f)/.118f);
    if(protect>0){
        Vec demand=add(mul(flat(sub(s->position,cop)),n),vec(-torque.y,torque.x,0));
        Vec stable=mul(demand,1/clamp(s->position.z-cop.z,.55f,1.45f));
        force=cap(mixV(force,stable,.75f*protect*clamp(4*a->startle,0,1)),n*traction);
    }
    for(int k=0;k<2;k++){
        Vec pad=point[k];
        Vec local=shoe[k];
        Vec reaction=mul(force,weight[k]*mu[k]/traction);
        reaction.z=n*weight[k];
        f->load[k]=reaction.z;
        // Barycentric load sharing along the foot preserves total normal
        // force and the sagittal centre of pressure used by the solver.
        float *zone=frame->pad[k];
        float heelShare=clamp((.104f-local.y/w)/.168f,0,1);
        float toeShare=clamp((local.y/w-.104f)/.090f,0,1);
        zone[0]=reaction.z*heelShare;zone[3]=reaction.z*toeShare;
        float ball=reaction.z*(1-heelShare-toeShare);
        zone[1]=ball*(.5f+local.x/(.082f*w));zone[2]=ball-zone[1];
        float scale=1/(m*9.81f);
        float normal=zone[0]+zone[1]+zone[2]+zone[3];
        float ratioUsed=length(flat(reaction))/clamp(mu[k]*normal,1,3000);
        record->sole[k]=(SoleSense){normal*scale,ratioUsed,zone[0]*scale,zone[3]*scale};
        drive.moment[k]=cross(sub(pad,s->position),reaction);
        sum=add(sum,drive.moment[k]);
        total=add(total,reaction);
    }
    float twist=clamp(torque.z-sum.z,-.045f*n*traction,.045f*n*traction);
    for(int k=0;k<2;k++)drive.moment[k].z+=weight[k]*twist;
    f->force=total;f->pressure=cop;
    Vec before=s->speed;
    integratePosture(s,f,&drive,impact);
    record->unexpected=flat(sub(sub(s->speed,before),mul(total,dt/m)));
    frame->root=(Pose){vec(s->position.x,s->position.y,origin.z),walkAngle(yaw),0};
    frame->friction=traction;frame->travel=drive.travel;
}

// The eyes lead the trunk into a turn. A change in support height or
// grip draws attention to the approach, then the gaze returns to the goal.
// Filter on the simulation clock so scrubbing cannot change the head pose.
static void lookAhead(WalkFrame *frames,int count){
    float turnLead=0,attention=0;
    for(int t=0;t<=count;t++){
        WalkFrame *f=frames+t;
        const WalkFrame *early=frames+minI(count,t+72),*late=frames+minI(count,t+156);
        float angle=walkAngle(late->root.angle-f->root.angle)*DEG;
        float edge=absolute(early->root.position.z-f->root.position.z)+
            absolute(late->root.position.z-early->root.position.z);
        float slip=clamp(.72f-late->friction,0,1);
        float risk=clamp(8*edge+.47f*slip+.54f*absolute(late->friction-f->friction),0,1);
        turnLead+=(clamp(angle,-.76f,.76f)-turnLead)*dt/(.10f+dt);
        attention+=(risk-attention)*dt/((risk>attention?.085f:.23f)+dt);
        float focus=f->travel*smooth((count-t)/96.f);
        f->lookTurn=turnLead*focus;f->watchGround=attention*focus;
    }
}
// Equal impulses in N s for all actors. Direction is relative to the
// facing at contact, held fixed in world space for the whole pulse.
static Vec disturbance(const WalkPlan *p,const WalkFrame *frames,int t){
    static const Vec axes[]={{0,1,0},{0,-1,0},{-1,0,0},{1,0,0}};
    static const float impulse[]={0,4,7,9,14,26,42};
    for(int j=0;j<COUNT(p->pushes);j++){
        WalkPush v=p->pushes[j];
        int elapsed=t-v.tick;
        if(!v.level||elapsed<=0)break;
        if(elapsed>=PULSE_TICKS)continue;
        Vec axis=turn(axes[v.direction],frames[v.tick].root.angle);
        return mul(axis,impulse[v.level]*(1-cosine(2*PI*elapsed/PULSE_TICKS))/(PULSE_TICKS*dt));
    }
    return vec(0,0,0);
}
// Use changes of velocity, not the actor's speed. A steady translation
// should not drag the skin backwards. Keep the inertial contribution
// separate from motor feedback and the next tick's active muscle field.
static void gaitTissue(WalkFrame *f,int t){
    if(!t){memset(&f->lag,0,sizeof f->lag);memset(&f->garment,0,sizeof f->garment);return;}
    f->lag=f[-1].lag;
    f->garment=f[-1].garment;
    const BalanceFrame *a=&f->body,*prev=&f[-1].body;
    float yaw=-f->root.angle;
    Vec delta=turn(sub(a->velocity,prev->velocity),yaw);
    for(int k=0;k<2;k++){
        Vec arm={0},foot={0},trunk={0};
        if(t>1){
            const BalanceFrame *old=&f[-2].body;
            Vec da=sub(sub(a->arm[k],prev->arm[k]),sub(prev->arm[k],old->arm[k]));
            Vec ds=sub(sub(a->trunk,prev->trunk),sub(prev->trunk,old->trunk));
            Vec df=sub(sub(a->foot[k],prev->foot[k]),sub(prev->foot[k],old->foot[k]));
            arm=turn(cross(mul(da,1/dt),vec(0,0,-.36f)),yaw);
            trunk=turn(cross(mul(ds,1/dt),vec(k?.13f:-.13f,0,.27f)),yaw);
            foot=turn(mul(df,1/dt),yaw);
        }
        TissueLag *q=f->lag.side[k];
        moveTissue(q,add(delta,arm),f->startle,0,dt);
        moveTissue(q+1,mixV(delta,foot,.42f),f->pool[k].support,.12f*f->bearing[k],dt);
        moveTissue(q+2,add(delta,trunk),a->response,0,dt);
        offsetLayers(f->body.field.side[k],q,1);
        Vec change[]={add(delta,arm),mixV(delta,foot,.42f),add(delta,trunk)};
        float turnBy=f[-1].root.angle-f->root.angle;
        for(int j=0;j<3;j++){
            ClothLag *g=f->garment.side[k]+j;
            g->drift=turn(g->drift,turnBy);g->rate=turn(g->rate,turnBy);
            advanceDrape(&g->drift,&g->rate,mul(change[j],-1),j==1?.08f*a->load[k]:0,dt);
        }
    }
}
static void simulate(Playback *out,const WalkPlan *p,int count){
    Step steps[WALK_STEPS];
    schedule(p,steps);
    Preview *preview=allocate((count+1)*sizeof *preview);
    anticipate(p,steps,preview,count);
    Walker *a=allocate(sizeof *a);
    memset(a,0,sizeof *a);
    standing(&a->state,walkWidth(p),walkHeight(p));
    personalize(&a->state,p->physique);
    for(int k=0;k<2;k++)a->fatigue[k]=.0001f*p->initialLoss[k];
    for(int k=0;k<2;k++)a->wet[k]=(float)(p->initialWet&(1<<k));
    int swing=0;
    for(int t=0;t<=count;t++){
        if(swing<p->count&&t>=steps[swing].begin){
            const Step *step=steps+swing;
            transfer(a,step,t,swing+2<p->count);
            if(t==step->land){
                a->wet[step->k]=(float)(p->goal[swing].surface&WET_SHOE);
                swing++;
            }
        }
        drive(a,out->frame+t,preview+t,steps,1,disturbance(p,out->frame,t));
        gaitTissue(out->frame+t,t);
    }
    lookAhead(out->frame,count);
    release(preview);release(a);
    out->plan=*p;
}
static BOOL identical(const WalkPlan *a,const WalkPlan *b){
    for(int j=0;j<(int)sizeof *a;j++)if(((const U8 *)a)[j]!=((const U8 *)b)[j])return FALSE;
    return TRUE;
}
static const WalkFrame *walkTick(const WalkPlan *p,int t){
    for(int i=0;i<COUNT(cache);i++)if(identical(&cache[i].plan,p))return cache[i].frame+t;
    Playback *out=cache+nextSlot;
    nextSlot=(nextSlot+1)%COUNT(cache);
    simulate(out,p,walkTicks(p));
    return out->frame+t;
}
const WalkFrame *walkAt(const WalkPlan *p,int frame){
    int count=walkTicks(p);
    if(!count)return NULL;
    int tick=limit((frame*BALANCE_HZ+p->fps/2)/p->fps,0,count);
    return walkTick(p,tick);
}
BOOL settledWalk(const WalkPlan *p){
    int n=walkTicks(p);
    if(n<=0)return FALSE;
    const WalkFrame *a=walkTick(p,0);
    const BalanceFrame *last=&a[n].body;
    Vec goal=mixV(landingPoint(p->goal[p->count-2]),landingPoint(p->goal[p->count-1]),.5f);
    if(!(last->steps==p->count&&length(flat(sub(goal,last->com)))<.012f&&length(last->velocity)<.028f))return FALSE;
    for(int i=1;i<=n;i++){
        const BalanceFrame *f=&a[i].body;
        if(!(length(f->trunk)<.42f&&length(f->velocity)<2.6f&&
            f->com.z-f->pressure.z>.62f*walkHeight(p)))return FALSE;
        if(f->steps!=a[i-1].body.steps){
            int j=f->steps-1;
            Vec goalFoot=add(landingPoint(p->goal[j]),a[i].placement);
            if(!(length(sub(f->foot[p->lead^(j&1)],goalFoot))<.012f))return FALSE;
        }
    }
    return TRUE;
}
const WalkFrame *walkSamples(const WalkPlan *p){
    return walkTicks(p)?walkTick(p,0):NULL;
}
// Test the moving support before releasing it. Require sustained escape
// after the last pulse, not an isolated peak or a failed obstacle edit.
// Keep the pulse complete even at 25 fps. Time is local to this beat.
int lossFrame(const WalkPlan *p){
    if(!walkTicks(p)||!p->pushes[0].level||settledWalk(p))return -1;
    int last=0;
    while(last+1<COUNT(p->pushes)&&p->pushes[last+1].level)last++;
    int start=p->pushes[last].tick;
    const WalkFrame *a=walkSamples(p);
    float h=walkHeight(p),capacity=relativeLevel(p->physique.strength);
    int outside=0;
    for(int t=start+REFLEX_TICKS;t<=start+BALANCE_HZ/2;t++){
        const WalkFrame *f=a+t;
        float tilt=length(flat(f->body.trunk));
        float fatigue=.5f*(f->fatigue[0]+f->fatigue[1]);
        float reserve=h*(.102f+.06f*capacity*(1-fatigue)+.045f*f->travel);
        float escape=f->captureError+.28f*h*tilt;
        if(escape>reserve&&f->startle>.025f)outside++;
        else outside=maxI(0,outside-2);
        if(t>=start+PULSE_TICKS+10&&outside>=12){
            return (t*p->fps+BALANCE_HZ-1)/BALANCE_HZ;
        }
    }
    return -1;
}
Pose walkMark(const Beat *b,const WalkPlan *p,int frame){
    if(frame<=b->first)return b->from;
    if(frame>=b->last)return b->to;
    const WalkFrame *sample=walkAt(p,frame-b->first);
    if(!sample)return b->from;
    Pose a=b->from;
    a.position=add(a.position,turn(sample->root.position,a.angle));
    a.angle=walkAngle(a.angle+sample->root.angle);
    return a;
}
static BOOL measure(const WalkPlan *p,int label){
    int n=walkTicks(p);
    const WalkFrame *a=walkTick(p,0);
    const BalanceFrame *last=&a[n].body;
    Vec goal=mixV(landingPoint(p->goal[p->count-2]),landingPoint(p->goal[p->count-1]),.5f);
    float peak=0,rot=0,offset=0,twist=0,glide=0,bend=0;
    int heel=0,forefoot=0,toe=0;
    for(int i=1;i<=n;i++){
        const BalanceFrame *f=&a[i].body,*prev=&a[i-1].body;
        float v=length(f->velocity),r=length(f->trunk);
        if(v>peak)peak=v;
        if(r>rot)rot=r;
        twist+=absolute(f->trunk.z-f->hip.z);
        glide+=absolute(f->blade[0].x-f->blade[1].x);
        bend+=length(sub(f->lumbar,mixV(f->hip,f->trunk,.5f)));
        Vec net=f->force;net.z-=9.81f*f->mass;
        if(!(length(sub(sub(f->spin,prev->spin),mul(f->torque,dt)))<.0002f&&
            length(sub(sub(f->velocity,prev->velocity),mul(net,dt/f->mass)))<.00001f&&
            length(flat(f->force))<=f->force.z*a[i].friction+.001f&&
            absolute(f->load[0]+f->load[1]-f->force.z)<.001f))return FALSE;
        for(int k=0;k<2;k++){
            if(f->load[k]<0||(f->lift[k]>0&&f->load[k]>0))return FALSE;
            const float *pad=a[i].pad[k];
            float total=pad[0]+pad[1]+pad[2]+pad[3];
            if(absolute(total-f->load[k])>.001f||absolute(f->pitch[k]-prev->pitch[k])>.035f)return FALSE;
            if(f->pitch[k]>.03f&&pad[0]>15)heel++;
            if(pad[1]+pad[2]>100)forefoot++;
            if(f->pitch[k]<-.06f&&pad[3]>15)toe++;
            if(f->load[k]&&prev->load[k]&&length(sub(f->foot[k],prev->foot[k]))>.00001f)return FALSE;
        }
        if(f->steps!=prev->steps){
            int j=f->steps-1;
            float drift=length(sub(f->foot[p->lead^(j&1)],landingPoint(p->goal[j])));
            if(drift>offset)offset=drift;
        }
    }
    float error=length(flat(sub(goal,last->com))),speed=length(last->velocity);
    if(!label){
        WCHAR note[128];
        wsprintfW(note,L"Roll loaded samples heel %d ball %d toe %d\r\n",heel,forefoot,toe);logLine(note);
        if(!heel||!forefoot||!toe)return FALSE;
        wsprintfW(note,L"Spine mean relative turn %d mrad, lumbar residual %d urad, blade difference %d um\r\n",
            (int)(1000*twist/n),(int)(1000000*bend/n),(int)(1000000*glide/n));logLine(note);
        if(!(twist>.012f*n&&glide>.002f*n&&bend>.0001f*n))return FALSE;
    }
    WCHAR msg[192];wsprintfW(msg,L"Walking %d ticks %d steps %d rot %d mrad peak %d foot %d mm err %d mm end %d mm/s\r\n",
        label,n,last->steps,(int)(1000*rot),(int)(1000*peak),(int)(1000*offset),(int)(1000*error),(int)(1000*speed));logLine(msg);
    return settledWalk(p);
}
// Apply an identical lateral velocity impulse during double support.
// Only the extrapolated acceleration term differs between these runs.
static BOOL controlTests(void){
    static Walker a;
    static WalkFrame f;
    // Same commanded push-off. Only the measured traction reserve
    // differs. Saturation must recruit stabilizers and ease propulsion.
    Synergy readout[2];
    for(int k=0;k<2;k++){
        memset(&a,0,sizeof a);
        standing(&a.state,1,1);
        Preview test={.pitch={-.18f,0},.travel=1};
        for(int tick=0;tick<40;tick++){
            a.delay[0].sole[0]=(SoleSense){1,(float)k,0,.75f};
            sense(&a,&f);
            readout[k]=groups(&a,&test,0,1,0,.15f,1,0);
        }
    }
    if(!(readout[1].propel<.65f*readout[0].propel&&readout[1].brake>readout[0].brake+.21f&&
        readout[1].stabilize>readout[0].stabilize+.26f))return FALSE;
    float peak[2]={0},error[2]={0};
    Preview q={.right=.5f,.step=-1};
    for(int run=0;run<2;run++){
        memset(&a,0,sizeof a);
        standing(&a.state,1,1);
        for(int t=0;t<480;t++){
            if(t==60)a.state.speed.x+=.27f;
            drive(&a,&f,&q,NULL,(float)run,vec(0,0,0));
            float offset=absolute(f.body.com.x);
            if(offset>peak[run])peak[run]=offset;
            error[run]+=offset*dt;
            if(!(length(f.correction)<=.260f))return FALSE;
        }
        if(absolute(f.body.com.x)>.002f)return FALSE;
    }
    float force[2];
    for(int run=0;run<2;run++){
        standing(&a.state,1,1);
        StanceDrive d={0};
        d.pool[0].brake=.7f*run;
        for(int t=0;t<36;t++)stepSupported(&a.state.body,&d,dt);
        force[run]=a.state.body.field.bank[0].path[VASTI].force;
    }
    WCHAR msg[150];
    wsprintfW(msg,L"Predict lateral peak %d -> %d um, integrated error %d -> %d um s, braking vasti %d -> %d N\r\n",
        (int)(peak[0]*1e6f),(int)(peak[1]*1e6f),(int)(error[0]*1e6f),(int)(error[1]*1e6f),
        (int)force[0],(int)force[1]);logLine(msg);
    return peak[1]<.98f*peak[0]&&error[1]<error[0]&&force[1]>force[0]+30;
}
BOOL walkTests(void){
    if(!controlTests())return FALSE;
    if(!jointTests())return FALSE;
    for(int test=0;test<6;test++){
        WalkPlan p={.count=9,.height=180,.fps=24};
        if(test==4){p.height=150;p.build=120;}
        if(test==5){p.height=205;p.build=80;}
        for(int i=0;i<p.count;i++){
            float side=i%2?1.f:-1.f;
            int wet=test==1||test==3;
            float y=(wet?.28f:.49f)*minI(8,i+1);
            float x=side*.075f;
            if(i>=7){x=side*.105f;y+=side*.045f;}
            float height=test==2&&i>=2&&i<=4?.12f:0;
            p.goal[i]=(Landing){(short)(1000*x),(short)(1000*y),(short)(1000*height),0,wet?128:0};
        }
        if(test==1)p.initialWet=3;
        if(!measure(&p,test))return FALSE;
        const WalkFrame *samples=walkSamples(&p);
        int end=walkTicks(&p),last=end-FINISH;
        const WalkFrame *early=samples+last-55;
        if(!(early->pool[0].brake+early->pool[1].brake>.04f&&
             samples[end].pool[0].brake+samples[end].pool[1].brake<.005f&&
             samples[last].fatigue[0]>samples[end].fatigue[0]))return FALSE;
    }
    return TRUE;
}
