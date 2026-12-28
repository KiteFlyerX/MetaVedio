#include "dynamics.h"

// Reduced rotational dynamics about the authored pose. Each segment
// carries a spatial angular momentum and a rotating principal axis.
// Inertias (kg m^2) include part of the mass coupled to that segment.
typedef struct {float axial,transverse;} Inertia;
static const Inertia inertia[ROTORS]={
    {.39f,.72f},{.21f,.44f},{.66f,1.58f},
    {.135f,.19f},{.135f,.19f},{.090f,.129f},{.090f,.129f},
    {.052f,.071f},{.052f,.071f},{.156f,.48f},{.156f,.48f},
    {.095f,.24f},{.095f,.24f},{.052f,.10f}
};
void setupLinks(LinkSystem *s,float width,float height){
    memset(s,0,sizeof *s);
    s->breadth=width;s->stature=height;
    s->strength=s->endurance=1;
    s->scale=clamp(width*width*width*width*height,.43f,2.4f);
    float pitchScale=clamp(width*width*height*height*height,.43f,2.4f);
    for(int j=0;j<ROTORS;j++){
        s->axial[j]=1/(inertia[j].axial*s->scale);
        s->transverse[j]=1/(inertia[j].transverse*pitchScale);
        s->pose[j].w=1;s->axis[j].z=1;
    }
}
void applyMoment(LinkSystem *s,int part,Vec impulse){
    s->momentum[part]=add(s->momentum[part],impulse);
    s->applied=add(s->applied,impulse);
}
Vec linkSpin(const LinkSystem *s){
    Vec sum={0};
    for(int i=0;i<ROTORS;i++)sum=add(sum,s->momentum[i]);
    return sum;
}
static Vec velocity(const LinkSystem *s,int i){
    Vec a=s->axis[i],p=s->momentum[i];
    return add(mul(p,s->transverse[i]),mul(a,dot(a,p)*(s->axial[i]-s->transverse[i])));
}
static Rotation product(Rotation q,Rotation r){
    return (Rotation){add(add(mul(q.v,r.w),mul(r.v,q.w)),cross(q.v,r.v)),q.w*r.w-dot(q.v,r.v)};
}
// Shortest rotation vector. The rational approximation avoids acos and
// has a well-defined derivative at rest. Only used for posture feedback.
static Vec rotationVector(Rotation q){
    float sign=q.w<0?-1.f:1.f;
    float t=1-sign*q.w;
    return mul(q.v,sign*(2+t*(.6666667f+t*(.2666667f+.16f*t))));
}
static void integrateLink(LinkSystem *s,int i,float dt){
    Vec step=mul(velocity(s,i),dt*.5f);
    Rotation q=product((Rotation){step,1},s->pose[i]);
    float inv=1/root(q.w*q.w+dot(q.v,q.v));
    q.v=mul(q.v,inv);q.w*=inv;
    s->pose[i]=q;
    s->angle[i]=rotationVector(q);
    Vec z=vec(0,0,1),t=mul(cross(q.v,z),2);
    s->axis[i]=add(z,add(mul(t,q.w),cross(q.v,t)));
}

// A child has one antagonist pair per axis, indexed by the child.
// The hip entry is reserved for the stance controller at the floor.
typedef struct {int child,parent;float spring,damping,strength;} Joint;
static const Joint chain[]={
    {WRIST_L,ELBOW_L,156,4.7f,12},{WRIST_L+1,ELBOW_L+1,156,4.7f,12},
    {ELBOW_L,SHOULDER_L,174,6.3f,21},{ELBOW_L+1,SHOULDER_L+1,174,6.3f,21},
    {SHOULDER_L,THORAX,222,9.5f,30},{SHOULDER_L+1,THORAX,222,9.5f,30},
    {NECK,THORAX,56,3.2f,9},
    {THORAX,LUMBAR,212,32,34},{LUMBAR,HIP_RING,244,34,42},
    {FEMUR_L,HIP_RING,190,32,33},{FEMUR_L+1,HIP_RING,190,32,33},
    {TIBIA_L,FEMUR_L,176,27,28},{TIBIA_L+1,FEMUR_L+1,176,27,28}
};
static float driveAbs(float x){return x<0?-x:x;}
static float peak(Vec x){
    float a=driveAbs(x.x),b=driveAbs(x.y),c=driveAbs(x.z);
    if(a<b)a=b;
    return a>c?a:c;
}
float motorLevel(const Motor *m){
    float a=peak(m->positive),b=peak(m->negative);
    return a>b?a:b;
}
static float activate(float a,float command,float dt){
    float tau=command>a?.026f:.106f;
    return a+(command-a)*dt/(tau+dt);
}
// One side shortens while the antagonist lengthens. Excitation is
// delayed, mechanical length and shortening speed affect torque now.
static float fibre(float *pos,float *neg,float reflex,float ready,float stretch,float speed,float dt){
    *pos=activate(*pos,clamp(ready-reflex,0,1),dt);
    *neg=activate(*neg,clamp(ready+reflex,0,1),dt);
    float length=clamp(1-1.45f*stretch*stretch,.26f,1);
    float slope=clamp(1.65f*stretch+.115f*speed,-.72f,.72f);
    return length*(*pos*(1-slope)-*neg*(1+slope));
}
// A change in head orientation recruits both arms even if neither elbow
// has been disturbed. The hand on the falling side opens out farther.
// The head signal goes through the same latency and force limits as
// local spindle feedback. It cannot directly rotate a link or add spin.
static Vec balanceSignal(const LinkSystem *s){
    Vec sensed=add(s->angle[NECK],mul(velocity(s,NECK),.085f));
    return mul(sensed,clamp((root(dot(sensed,sensed))-.012f)*24,0,1));
}
static void excite(LinkSystem *s,int i,Vec stretch,Vec speed,Vec balance,float capacity,float dt,const StanceDrive *stance){
    Motor *m=s->muscle+i;
    Vec prior=m->delay[s->cursor];
    Vec correction=add(mul(stretch,2.15f),mul(speed,.057f));
    if(i==NECK)correction=add(correction,mul(balance,.82f));
    if(i==SHOULDER_L||i==SHOULDER_L+1){
        float side=i==SHOULDER_L?-1.f:1.f;
        correction.x-=1.72f*balance.x-.42f*side*balance.z;
        correction.y+=side*.79f*driveAbs(balance.x)+1.68f*balance.y;
    }
    if(i==ELBOW_L||i==ELBOW_L+1)correction.x-=1.52f*driveAbs(balance.x);
    m->delay[s->cursor]=correction;
    float ready=.52f*clamp(s->prepare,0,1);
    if(stance){
        const Synergy *l=stance->pool,*r=l+1;
        float stop=l->brake+r->brake;
        if(i==THORAX||i==LUMBAR){
            prior.y+=.16f*(r->stabilize-l->stabilize);
            prior.x-=.046f*stop;
            ready+=.09f*stop;
        }else if(i>=SHOULDER_L&&i<ELBOW_L){
            // The opposite arm checks the forward swing during braking.
            const Synergy *other=stance->pool+1-(i-SHOULDER_L);
            prior.x+=.14f*other->brake-.08f*other->propel;
            ready+=.085f*other->stabilize;
        }else if(i>=FEMUR_L&&i<NECK){
            const Synergy *g=stance->pool+((i-FEMUR_L)&1);
            ready+=.12f*g->stabilize+.09f*g->brake;
        }
    }
    if(stance&&stance->travel&&(i==LUMBAR||i==THORAX)){
        // The oblique pair opposes the leading hip. Lateral stabilisers
        // respond to unilateral support. Both act across internal joints.
        float split=s->stride[1]-s->stride[0];
        float tilt=(s->load[1]-s->load[0])*stance->travel;
        prior.z-=split*(i==LUMBAR?.89f:1.18f);
        prior.y-=tilt*(i==LUMBAR?.71f:.48f);
        prior.x+=.16f*(s->flexion[0]+s->flexion[1])*stance->travel;
        capacity*=1+.42f*stance->travel;
    }
    if(i>=SHOULDER_L&&i<FEMUR_L){
        int side=(i-SHOULDER_L)&1;
        if(i<ELBOW_L)prior.x-=s->stride[side];
        else if(i<WRIST_L)prior.x-=.25f*driveAbs(s->stride[side]);
        float brace=s->guard[side],load=s->cushion[side];
        prior.x+=i<ELBOW_L?-.45f*brace:i<WRIST_L?.24f*brace-.42f*load:.19f*brace;
        ready=clamp(ready+.16f*brace+.47f*load,0,.89f);
    }
    if(s->routed&&i>=FEMUR_L&&i<NECK){
        int foot=(i-FEMUR_L)&1;
        float load=s->load[foot];
        if(i<TIBIA_L)prior.x+=.52f*s->stride[foot];
        ready=clamp(ready+load*(.06f+.33f*s->flexion[foot]),0,.85f);
        if(i>=TIBIA_L)prior.x-=load*(.055f+.29f*s->flexion[foot]);
    }
    Vec net;
    net.x=fibre(&m->positive.x,&m->negative.x,prior.x,ready,stretch.x,speed.x,dt);
    net.y=fibre(&m->positive.y,&m->negative.y,prior.y,ready,stretch.y,speed.y,dt);
    net.z=fibre(&m->positive.z,&m->negative.z,prior.z,ready,stretch.z,speed.z,dt);
    float work=clamp(motorLevel(m),0,1);
    m->fatigue=clamp(m->fatigue+dt*(.085f*work*work/s->endurance-.24f*s->endurance*(1-work)*m->fatigue),0,.55f);
    capacity*=s->strength;
    m->torque=mul(net,capacity*s->scale*(1-m->fatigue));
    if(s->routed&&i>=SHOULDER_L&&i<NECK)
        m->torque.x=tendonMoment(s,i,stretch.x,speed.x,capacity,dt);
}
static Vec strain(const LinkSystem *s,const Joint *j){
    Rotation q=s->pose[j->parent];
    q.v=mul(q.v,-1);
    return rotationVector(product(s->pose[j->child],q));
}
// Implicit passive tissue plus active muscle torque. Co-contraction
// increases short-range stiffness even at zero net drive. Each impulse
// is deposited once with opposite signs, including the motor component.
static void transmit(LinkSystem *s,const Joint *j,Vec delta,float dt,float heading){
    int a=j->child,b=j->parent;
    const Motor *m=s->muscle+a;
    Vec rate=sub(velocity(s,a),velocity(s,b));
    float co=clamp(peak(add(m->positive,m->negative))-peak(sub(m->positive,m->negative)),0,1);
    float k=j->spring*s->scale*(1+1.42f*co),c=j->damping*s->scale*(1+.62f*co)+dt*k;
    if(s->routed){
        // The actor initiating the push knows its timing. Bracing the
        // trunk and shoulders engages additional stabilisers in advance.
        float hold=s->prepare;
        k*=1+hold*2.55f;c*=1+hold*.91f;
    }
    float inv=1/(1+dt*c*(s->axial[a]+s->axial[b]));
    float side=1/(1+2.95f*dt*c*(s->transverse[a]+s->transverse[b]));
    Vec restoring=add(mul(delta,k),mul(rate,c));
    Vec motor=heading?turn(m->torque,heading):m->torque;
    Vec impulse=vec((2.95f*restoring.x-motor.x)*side*dt,
        (2.95f*restoring.y-motor.y)*side*dt,(restoring.z-motor.z)*inv*dt);
    s->momentum[a]=sub(s->momentum[a],impulse);
    s->momentum[b]=add(s->momentum[b],impulse);
}
// Redistribute a fraction of the sagittal drive to routed paths. The
// joint solver below deposits equal and opposite internal impulses.
static void spanJoints(LinkSystem *s,int k,const StanceDrive *stance,float dt){
    Motor *lift=s->muscle+SHOULDER_L+k,*elbow=s->muscle+ELBOW_L+k;
    Motor *hip=s->muscle+FEMUR_L+k,*knee=s->muscle+TIBIA_L+k;
    float yaw=stance?-stance->heading:0;
    float shoulder=turn(s->angle[SHOULDER_L+k],yaw).x,thigh=turn(s->angle[FEMUR_L+k],yaw).x;
    float shin=turn(s->angle[TIBIA_L+k],yaw).x;
    float q[FLEX_AXES]={shoulder-turn(s->angle[THORAX],yaw).x,
        .48f+turn(s->angle[ELBOW_L+k],yaw).x-shoulder,
        thigh-turn(s->angle[HIP_RING],yaw).x,.24f+s->flexion[k]+thigh-shin,-shin};
    if(stance&&stance->travel){
        Vec joint=stance->gaitAngles[k];
        q[HIP_FLEX]+=stance->travel*joint.x;
        q[KNEE_FLEX]+=stance->travel*(joint.y-.24f-s->flexion[k]);
        q[ANKLE_FLEX]+=stance->travel*joint.z;
    }
    float effort[PATH_COUNT]={
        .68f*elbow->positive.x+.32f*lift->positive.x,.71f*elbow->negative.x+.29f*lift->negative.x,
        elbow->positive.x,.63f*knee->positive.x+.37f*hip->positive.x,knee->positive.x,
        .57f*knee->negative.x+.43f*hip->negative.x,.46f*knee->negative.x+.10f*s->load[k],
        .14f*s->load[k],.06f*s->load[k],hip->negative.x
    };
    if(stance){
        float ext=stance->extend[k],ankle=stance->ankle[k],liftFoot=stance->swing[k];
        effort[RECTUS_FEMORIS]+=.44f*ext+.38f*liftFoot;
        effort[VASTI]+=.64f*ext;
        effort[HAMSTRINGS]+=.48f*liftFoot+.18f*ext;
        effort[GLUTEUS]+=.40f*ext;
        effort[GASTROCNEMIUS]+=.39f*ankle;
        effort[SOLEUS]+=.58f*ankle;
        effort[TIBIALIS]+=.36f*liftFoot-.68f*ankle;
        effort[LONG_BICEPS]+=.31f*s->guard[k];
        // A single recruitment envelope spans several muscle paths. The
        // simultaneous flexor/extensor drive stiffens a braking knee.
        const Synergy *g=stance->pool+k;
        effort[GLUTEUS]+=.21f*g->support+.19f*g->propel+.22f*g->brake;
        effort[VASTI]+=.15f*g->support+.24f*g->brake+.08f*g->stabilize;
        effort[HAMSTRINGS]+=.16f*g->brake+.13f*g->clear+.09f*g->stabilize;
        effort[RECTUS_FEMORIS]+=.15f*g->clear+.08f*g->support;
        effort[SOLEUS]+=.21f*g->propel+.065f*g->stabilize;
        effort[GASTROCNEMIUS]+=.14f*g->propel;
        effort[TIBIALIS]+=.22f*g->clear+.15f*g->brake+.065f*g->stabilize;
    }
    MuscleBank *bank=s->field.bank+k;
    pullTendons(bank,q,effort,s->stature,s->breadth,s->strength,dt);
    const float *moment=bank->moment;
    lift->torque.x=.91f*lift->torque.x+.09f*moment[ARM_RAISE];
    elbow->torque.x=.85f*elbow->torque.x+.15f*moment[ARM_BEND];
    hip->torque.x=.84f*hip->torque.x+.065f*moment[HIP_FLEX];
    knee->torque.x=.84f*knee->torque.x-.063f*moment[KNEE_FLEX];
}
static void plant(LinkSystem *s,int side,float load,Vec braking,float dt){
    int j=TIBIA_L+side;
    float fraction=clamp(load,0,1);
    s->ankle[side]=vec(0,0,0);
    if(!fraction)return;
    Vec angle=s->angle[j],rate=velocity(s,j);
    Motor *ankle=s->muscle+HIP_RING;
    float stiffness=1+1.75f*motorLevel(ankle);
    Vec passive=add(mul(angle,stiffness*125),mul(rate,43));
    Vec request=vec(-3.55f*passive.x,-3.55f*passive.y,-passive.z);
    request=add(mul(request,s->scale*clamp(2*fraction,0,1)),mul(add(braking,ankle->torque),fraction));
    float limit=fraction*72*s->scale;
    if(s->routed){
        request=add(request,s->plantar[side]);
        request.x-=.11f*fraction*s->field.bank[side].moment[ANKLE_FLEX];
        float weight=72*s->breadth*s->breadth*s->stature*9.81f;
        limit+=fraction*s->prepare*.152f*weight;
    }
    float length=root(dot(request,request));
    Vec torque=length>limit?mul(request,limit/length):request;
    s->ankle[side]=torque;
    Vec impulse=mul(torque,dt);
    s->momentum[j]=add(s->momentum[j],impulse);
    sumImpulse(&s->ground,&s->rounding,impulse);
}
// Bounds are for the residual rotation about the active limb pose, in
// the parent's axes. Flexion is asymmetric, swing and twist share a cone.
// Project velocity, not Euler angles: opposing impulses cannot introduce
// net angular momentum, even when a foot is being unloaded.
typedef struct {float back,front,side,twist;} Limit;
static Limit rangeOf(int child){
    if(child==LUMBAR)return (Limit){.30f,.26f,.25f,.30f};
    if(child==THORAX)return (Limit){.35f,.25f,.27f,.39f};
    if(child==NECK)return (Limit){.55f,.54f,.43f,.68f};
    if(child>=TIBIA_L)return (Limit){.84f,.19f,.074f,.11f};
    if(child>=FEMUR_L)return (Limit){.42f,.91f,.49f,.43f};
    if(child>=WRIST_L)return (Limit){.69f,.67f,.35f,.46f};
    if(child>=ELBOW_L)return (Limit){.34f,1.25f,.12f,.39f};
    return (Limit){.72f,1.2f,.95f,.71f};
}
static Vec rotateAxis(Rotation r,Vec point){
    Vec t=mul(cross(r.v,point),2);
    return add(point,add(mul(t,r.w),cross(r.v,t)));
}
static Vec boundary(Limit limit,Vec u){
    float x=u.x>0?limit.front:limit.back;
    return vec(u.x/(x*x),u.y/(limit.side*limit.side),u.z/(limit.twist*limit.twist));
}
static float mobility(const LinkSystem *s,int i,Vec n){
    float axial=dot(n,s->axis[i]);
    return s->transverse[i]+axial*axial*(s->axial[i]-s->transverse[i]);
}
static void constrainLinks(LinkSystem *s,float heading,float dt){
    for(int pass=0;pass<10;pass++){
        int hits=0;
        for(int i=0;i<COUNT(chain);i++){
            const Joint *j=chain+(pass&1?COUNT(chain)-1-i:i);
            int child=j->child,parent=j->parent;
            Vec rate=sub(velocity(s,child),velocity(s,parent));
            Vec r=strain(s,j),future=add(r,mul(rate,dt));
            if(dot(future,future)<.073f*.073f)continue;
            Rotation basis=s->pose[parent],inverse=basis;
            inverse.v=mul(inverse.v,-1);
            Vec local=rotateAxis(inverse,future);
            if(heading)local=turn(local,-heading);
            Vec gradient=boundary(rangeOf(child),local);
            float level=dot(local,gradient);
            if(level<=1)continue;
            Vec normal=unit(rotateAxis(basis,heading?turn(gradient,heading):gradient));
            float cap=dot(future,normal)/root(level);
            float remaining=cap-dot(r,normal);
            float closing=dot(rate,normal)-remaining*(remaining<0?.34f:1)/dt;
            if(closing<=0)continue;
            float mass=1/(mobility(s,child,normal)+mobility(s,parent,normal));
            Vec impulse=mul(normal,closing*mass);
            s->momentum[child]=sub(s->momentum[child],impulse);
            s->momentum[parent]=add(s->momentum[parent],impulse);
            hits++;
        }
        if(!hits)break;
    }
}
static void turnWithSupport(LinkSystem *s,float left,float right,const StanceDrive *stance,float dt){
    if(dt<=0)return;
    Vec delta[COUNT(chain)];
    float heading=stance?stance->heading:0;
    Vec balance=turn(balanceSignal(s),-heading);
    for(int i=0;i<COUNT(chain);i++){
        const Joint *j=chain+i;
        delta[i]=strain(s,j);
        Vec rate=sub(velocity(s,j->child),velocity(s,j->parent));
        excite(s,j->child,turn(delta[i],-heading),turn(rate,-heading),balance,j->strength,dt,stance);
    }
    excite(s,HIP_RING,turn(s->angle[HIP_RING],-heading),turn(velocity(s,HIP_RING),-heading),balance,38,dt,stance);
    if(s->routed)for(int k=0;k<2;k++)spanJoints(s,k,stance,dt);
    s->cursor=(s->cursor+1)%REFLEX_TICKS;
    for(int i=0;i<COUNT(chain);i++)transmit(s,chain+i,delta[i],dt*.5f,heading);
    // Dampen residual whole-body rotation through planted feet only.
    if(stance){
        for(int k=0;k<2;k++){
            s->ankle[k]=stance->moment[k];
            Vec impulse=mul(s->ankle[k],dt);
            s->momentum[TIBIA_L+k]=add(s->momentum[TIBIA_L+k],impulse);
            sumImpulse(&s->ground,&s->rounding,impulse);
        }
    }else{
        Vec braking=mul(linkSpin(s),-4.1f);
        plant(s,0,left,braking,dt);plant(s,1,right,braking,dt);
    }
    for(int i=COUNT(chain)-1;i>=0;i--)transmit(s,chain+i,delta[i],dt*.5f,heading);
    constrainLinks(s,heading,dt);
    for(int i=0;i<ROTORS;i++)integrateLink(s,i,dt);
    if(s->routed)advanceFibres(s,dt);
}
void turnLinks(LinkSystem *s,float left,float right,float dt){
    turnWithSupport(s,left,right,NULL,dt);
}
void stepSupported(LinkSystem *s,const StanceDrive *stance,float dt){
    turnWithSupport(s,0,0,stance,dt);
}

BOOL jointTests(void){
    static LinkSystem body;
    for(int i=0;i<COUNT(chain);i++)for(int k=0;k<3;k++){
        setupLinks(&body,.90f,1.07f);
        int part=chain[i].child;
        Vec n=turn(k==0?vec(1,0,0):k==1?vec(0,1,0):vec(0,0,1),37);
        Vec axis=turn(n,-37);
        float radius=1/root(dot(axis,boundary(rangeOf(part),axis)));
        Vec kick=mul(n,1.45f*radius*240/mobility(&body,part,n));
        applyMoment(&body,part,kick);
        float work=dot(kick,velocity(&body,part));
        constrainLinks(&body,37,1.f/240);
        float after=0;
        for(int j=0;j<ROTORS;j++)after+=dot(body.momentum[j],velocity(&body,j));
        float error=peak(sub(kick,linkSpin(&body)));
        Vec d=turn(mul(sub(velocity(&body,part),velocity(&body,chain[i].parent)),1.f/240),-37);
        float cone=dot(d,boundary(rangeOf(part),d));
        if(!(after<work&&error<.0003f&&cone<1.02f)){
            WCHAR msg[120];wsprintfW(msg,L"Joint %d axis %d work %d impulse error %d micro cone %d per mille\r\n",
                part,k,(int)(after-work),(int)(error*1000000),(int)(1000*cone));logLine(msg);
            return FALSE;
        }
    }
    logLine(L"Joint limits: 13 links x 3 directions, passive work and angular impulse PASS\r\n");
    return TRUE;
}
BOOL driveTests(void){
    if(!jointTests())return FALSE;
    if(!tendonTests()||!fibreTests())return FALSE;
    static LinkSystem a,b;
    const float dt=1.f/240;
    // Initially there is no local stretch at either arm. The first
    // delayed elbow response must therefore come from the head cue.
    setupLinks(&a,1,1);
    applyMoment(&a,NECK,vec(.14f,.10f,0));
    for(int i=0;i<=REFLEX_TICKS;i++){
        turnLinks(&a,.5f,.5f,dt);
        const Motor *left=a.muscle+SHOULDER_L,*right=left+1;
        if(i<REFLEX_TICKS){
            if(motorLevel(left)||motorLevel(right)||motorLevel(a.muscle+ELBOW_L))return FALSE;
        }else if(a.muscle[ELBOW_L].positive.x<=0||left->positive.x<=0||
            right->negative.y<=left->negative.y)return FALSE;
    }
    Vec impulse=vec(1.12f,-.64f,1.6f);
    setupLinks(&a,1,1);setupLinks(&b,.91f,.95f);
    applyMoment(&a,WRIST_L,impulse);applyMoment(&b,SHOULDER_L+1,mul(impulse,-1));
    for(int k=0;k<240;k++){
        turnLinks(&a,0,0,dt);turnLinks(&b,0,0,dt);
        if(peak(sub(linkSpin(&a),impulse))>.00005f||peak(add(linkSpin(&a),linkSpin(&b)))>.00007f)return FALSE;
        if(peak(a.ground)||peak(b.ground))return FALSE;
        if(k<REFLEX_TICKS&&motorLevel(a.muscle+WRIST_L))return FALSE;
        if(k==REFLEX_TICKS&&!motorLevel(a.muscle+WRIST_L))return FALSE;
        if(k==24&&!(a.angle[ELBOW_L].z>a.angle[THORAX].z&&a.angle[THORAX].z>a.angle[HIP_RING].z&&
            a.angle[HIP_RING].z>0&&a.angle[THORAX].x>0&&a.angle[THORAX].y<0))return FALSE;
        for(int j=0;j<ROTORS;j++)if(driveAbs(dot(a.axis[j],a.axis[j])-1)>.00001f)return FALSE;
    }
    setupLinks(&a,1,1);setupLinks(&b,1,1);
    b.prepare=1;
    for(int i=0;i<72;i++)turnLinks(&b,.5f,.5f,dt);
    if(peak(linkSpin(&b))||peak(b.ground)||motorLevel(b.muscle+THORAX)<.48f)return FALSE;
    float passive=0,ready=0;
    for(int i=0;i<840;i++){
        if(i<56){
            Vec j=mul(impulse,.035f);
            applyMoment(&a,SHOULDER_L,j);applyMoment(&b,SHOULDER_L,j);
        }
        if(i==86)b.prepare=0;
        for(int k=0;k<2;k++){
            LinkSystem *s=k?&b:&a;
            turnLinks(s,i<70?0:.5f,i<70?1:.5f,dt);
            if(i<70&&peak(s->ankle[0]))return FALSE;
            if(peak(sub(sub(linkSpin(s),s->applied),s->ground))>.0001f)return FALSE;
            if(i==839&&(peak(linkSpin(s))>.021f||peak(s->angle[THORAX])>.007f||
                motorLevel(s->muscle+THORAX)>.01f))return FALSE;
        }
        if(peak(a.angle[THORAX])>passive)passive=peak(a.angle[THORAX]);
        if(peak(b.angle[THORAX])>ready)ready=peak(b.angle[THORAX]);
    }
    return ready<.85f*passive&&ready>.002f;
}
