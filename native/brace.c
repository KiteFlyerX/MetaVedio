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
static void transfer(BraceState *q,float a,float b,float j,float lift,BOOL recovering){
    // With graded effort the recipient integrates both impulses with the
    // ground and wall reactions in recoverStep. Apply them only once.
    if(!recovering){
        q->velocity-=j/(a*.68f);
        q->down-=lift/(a*.53f);
    }
    q->recoil+=j/(b*.74f);
    q->giveRate+=lift/(b*.59f);
    q->impulse+=j;q->liftImpulse+=lift;
}
static float swingPhase(const BraceState *q,int actor,float t){
    if(!q->liftOff[actor])return 0;
    return ramp(q->liftOff[actor],q->plant[actor],t)-
        ramp(actor?1.60f:1.85f,actor?2.12f:2.43f,t);
}
static void support(Exchange *x,int i,float t,float dt){
    const BraceState *q=&x->state;
    float u=swingPhase(q,i,t);
    int foot=x->swing[i];
    float weight=.5f;
    if(u>0&&u<1)weight=0;
    else if(u==1)weight+=.33f*clamp(q->capture[i]/q->step[i],0,1);
    float right=foot?weight:1-weight;
    turnLinks(x->body+i,1-right,right,dt);
}
static void stepToCatch(Exchange *x,const Brace *p,int i,float t,float dt){
    BraceState *q=&x->state;
    float sign=p->event==PARTNER_PULL?-1.f:1.f;
    float position=sign*(i?q->back:-q->travel);
    float velocity=sign*(i?q->recoil:-q->velocity);
    const LinkSystem *s=x->body+i;
    Vec momentum=mul(linkSpin(s),1/s->scale);
    float spin=momentum.z;
    // Add tangential velocity of the outside hip to forward capture.
    float ahead=position+(velocity+.052f*(spin<0?-spin:spin))*root(.97f*p->height[i]/9.81f);
    float ready=motorLevel(s->muscle+HIP_RING);
    ahead+=.11f*sign*s->angle[HIP_RING].x+.010f*sign*momentum.x;
    float sideways=x->sideShift[i]+.29f*x->sideVelocity[i]+.11f*s->angle[HIP_RING].y;
    if(oblique(p))ahead=root(ahead*ahead+sideways*sideways);
    q->capture[i]=ahead;
    if(!q->liftOff[i]){
        if(ahead<.052f+.027f*ready||!q->first)return;
        q->liftOff[i]=t+.074f;
        q->plant[i]=q->liftOff[i]+.326f;
        x->swing[i]=oblique(p)?sideways>0:(spin>0)^(sign<0);
        q->step[i]=.094f;
    }
    float remaining=q->plant[i]-t;
    if(remaining<=0)return;
    float target=clamp(.068f+ahead,.094f,sign<0?.132f:.232f);
    q->step[i]+=clamp(remaining*7,0,1)*dt*21*(target-q->step[i]);
}
// The partner faces the subject. Flip both horizontal axes to express
// vectors in their local frame, keeping Z vertical.
static Vec oppositeFrame(Vec v){return vec(-v.x,-v.y,v.z);}
static float absValue(float x){return x<0?-x:x;}
static void exchangeForces(Exchange *x,const Brace *p,int arm,float dt){
    const BraceState *q=&x->state;
    const HandLoad *h=x->hand+arm;
    float side=arm?1.f:-1.f;
    Vec a=vec(0,0,.975f*p->height[0]);
    Vec b=vec(0,handGap(p),.975f*p->height[1]);
    Vec force={0},moment={0};
    // Pad centres along the sleeve in the subject's standing frame.
    static const float height[PATCHES]={.016f,.088f,.095f,.090f,.078f,0};
    for(int k=0;k<PATCHES;k++){
        const FingerPad *pad=h->pad+k;
        float drive=p->event==PARTNER_PULL?-pad->traction:pad->pressure;
        float across=oblique(p)?(p->mirror?-.25f:.25f):0;
        if(p->level){
            float slope=p->event==OFF_AXIS_HIT?.64f:p->event==PARTNER_PULL?-.45f:.41f;
            across=p->mirror?-slope:slope;
        }
        Vec f=vec(across*drive,-drive*root(1-across*across),pad->shear);
        Vec at=vec(side*(.196f*p->width[0]+pad->lateral),
            .062f*p->width[0]+q->travel-h->closure,
            (1.257f+height[k])*p->height[0]-q->drop-clamp(x->sleeve[arm].slip,-.046f,.094f));
        force=add(force,f);
        moment=add(moment,cross(sub(at,a),f));
    }
    // Transport the same wrench to the other pelvic reference. Account
    // for the moment of linear impulses about the common stage origin.
    Vec orbital=cross(sub(a,b),force);
    Vec other=mul(add(moment,orbital),-1);
    sumImpulse(&x->orbital,&x->rounding,mul(orbital,dt));
    x->moment=add(x->moment,moment);
    x->lateral+=force.x;x->force-=force.y;x->torque-=moment.z;
    applyMoment(x->body,SHOULDER_L+arm,mul(moment,dt));
    applyMoment(x->body+1,WRIST_L+1-arm,mul(oppositeFrame(other),dt));
}
// During a pull the grip is compressive and only friction transports
// forward force. Opening the hand removes traction even under effort.
static void couple(Exchange *x,const Brace *p,float t,float dt,float request,float slide){
    BraceState *q=&x->state;
    BOOL pull=p->event==PARTNER_PULL;
    float drive=p->event==OFF_AXIS_HIT?.58f*(1-ramp(.47f,.81f,t)):pull?.48f:.43f;
    float angle=x->body[0].angle[THORAX].z-x->body[1].angle[THORAX].z;
    // In the matched trials only the recipient's preparation differs.
    if(oblique(p))angle=0;
    float bias=p->event?clamp((p->mirror?-drive:drive)+(pull?-.71f:.71f)*angle,-.76f,.76f):0;
    float traction=pull?.024f*ramp(.48f,.66f,t)*(1-ramp(.87f,1.08f,t)):0;
    if(p->level&&pull)traction=.032f*ramp(.35f,.435f,t)*(1-ramp(.59f,.684f,t));
    q->normal=0;q->friction=0;x->torque=0;x->force=0;
    x->moment=vec(0,0,0);x->lateral=0;
    for(int i=0;i<2;i++){
        float side=i?1.f:-1.f;
        int wrist=WRIST_L+1-i;
        LinkSystem *helper=x->body+1;
        float twist=helper->angle[wrist].z-helper->angle[ELBOW_L+1-i].z;
        float tilt=.013f+(p->event==STEADY||oblique(p)?0:.41f*side*twist);
        HandLoad *h=x->hand+i;
        float load=request*.5f*(1+side*bias);
        grasp(h,load,tilt,slide,p->slick?.115f:.55f,traction,dt);
        pressPad(x->sleeve+i,2*h->normal,slide,dt,p->slick?.115f:.55f);
        q->normal+=h->normal;
        q->friction+=h->shear;
        exchangeForces(x,p,i,dt);
    }
    pressPad(&q->pad,q->normal,slide,dt,p->slick?.115f:.55f);
    q->indent=q->pad.skin+q->pad.deep;
}
static void advance(Exchange *x,const Brace *p,float t,float dt){
    BraceState *q=&x->state;
    float a=mass(p,0),b=mass(p,1);
    float request=0;
    if(p->level){
        BOOL hit=p->event==OFF_AXIS_HIT,pull=p->event==PARTNER_PULL;
        float force=hit?243.f:pull?259.f:204.f;
        float gain=p->level==1?.28f:p->level==2?.61f:1.f;
        float u=ramp(.35f,hit?.397f:.43f,t)*(1-ramp(hit?.493f:.59f,hit?.635f:.69f,t));
        q->reach=ramp(.045f,.348f,t)*(1-ramp(.69f,.983f,t));
        request=force*gain*u;
        if(request>0&&!q->first)q->first=t;
        q->recoil-=dt*(106*q->back+19*q->recoil);
        q->giveRate+=dt*(87*(.00021f*q->normal-q->give)-14*q->giveRate);
    }else if(directed(p)){
        // A limited extension of the partner's arms supplies the effort.
        // Arm span, current separation and the recipient's speed feed back.
        float effort=ramp(.391f,.535f,t)*(1-ramp(.78f,1.06f,t));
        q->reach=ramp(.034f,.38f,t)*(1-ramp(1.07f,1.49f,t));
        float extension=q->back-q->travel;
        if(oblique(p)){
            request=effort*clamp(136,0,3.4f*b);
        }else if(p->event==PARTNER_PUSH){
            float closing=q->velocity-q->recoil;
            request=effort*clamp(176-1180*extension+95*closing,0,3.4f*b);
        }else request=effort*clamp(148+380*extension,0,3.1f*b);
        if(request>0&&!q->first)q->first=t;
        float forward=q->plant[0]?ramp(q->plant[0]-.10f,q->plant[0]+.06f,t):0;
        float rear=q->plant[1]?ramp(q->plant[1]-.1f,q->plant[1]+.08f,t):0;
        float tension=motorLevel(x->body[0].muscle+HIP_RING);
        q->velocity-=dt*((38+20*forward+46*tension)*q->travel+(8+3*forward+6*tension)*q->velocity);
        q->recoil-=dt*((48+19*rear)*q->back+(9+2*rear)*q->recoil);
        float load=clamp(q->normal/157,0,1);
        q->down+=dt*(68*(.058f*load-q->drop)-13*q->down);
        q->giveRate+=dt*(62*(.039f*load-q->give)-12*q->giveRate);
    }else{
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
        request=touching?settle*clamp(spring,0,3.65f*b):0;
        float restoring=braking*(25*(q->travel-.206f*(1-stand))+6.8f*q->velocity);
        float drive=p->event==OFF_AXIS_HIT?42.f:39.6f;
        float acceleration=drive*onset*(1-onset)+5.4f*q->travel-1.70f*q->velocity-restoring;
        float planted=q->plant[1]?ramp(q->plant[1]-.06f,q->plant[1]+.08f,t):0;
        q->velocity+=dt*acceleration;
        q->recoil-=dt*((29+17*planted)*q->back+(6.8f+3*planted)*q->recoil);
        q->down+=dt*((.58f*q->travel-q->drop)*59-11*q->down);
        q->giveRate-=dt*(49*q->give+10*q->giveRate);
    }
    couple(x,p,t,dt,request,.72f*dt*(q->down-q->giveRate));
    transfer(q,a,b,dt*x->force,dt*q->friction,p->level!=0);
    if(!p->level){
        q->travel+=dt*q->velocity;
        q->drop+=dt*q->down;
    }
    q->back+=dt*q->recoil;q->give+=dt*q->giveRate;
    x->body[0].prepare=p->event==PREPARED_PUSH?ramp(.012f,.255f,t)*(1-ramp(.79f,1.30f,t)):0;
    x->body[1].prepare=.70f*q->reach;
    Vec residual=x->orbital;
    for(int i=0;i<2;i++){
        if(!i&&p->level){
            recoverStep(x,p,t,dt);
            residual=add(residual,sub(sub(linkSpin(x->body),x->body->ground),x->balance.wallSpin));
            continue;
        }
        // The actors face opposite directions so positive local X
        // motion on both sides carries equal and opposite world impulse.
        float tone=motorLevel(x->body[i].muscle+HIP_RING);
        x->sideVelocity[i]+=dt*(x->lateral/((i?b:a)*.63f)-
            (34+44*tone)*x->sideShift[i]-(8+7*tone)*x->sideVelocity[i]);
        x->sideShift[i]+=dt*x->sideVelocity[i];
        if(directed(p))stepToCatch(x,p,i,t,dt);
        else recovery(q,p,t,dt,i);
        support(x,i,t,dt);
        const LinkSystem *s=x->body+i;
        Vec spin=sub(linkSpin(s),s->ground);
        residual=add(residual,i?oppositeFrame(spin):spin);
    }
    if(absValue(residual.x)>x->errors.x)x->errors.x=absValue(residual.x);
    if(absValue(residual.y)>x->errors.y)x->errors.y=absValue(residual.y);
    if(absValue(residual.z)>x->errors.z)x->errors.z=absValue(residual.z);
    float norm=root(dot(residual,residual));
    if(norm>x->defect)x->defect=norm;
}
static BOOL sameTrial(const Brace *a,const Brace *b){
    return a->event==b->event&&a->mirror==b->mirror&&a->level==b->level&&
        a->wallId==b->wallId&&a->wall==b->wall&&a->soleGrip==b->soleGrip&&a->slick==b->slick&&a->assist==b->assist&&
        a->height[0]==b->height[0]&&a->height[1]==b->height[1]&&
        a->width[0]==b->width[0]&&a->width[1]==b->width[1];
}
static void integrate(Exchange *x,const Brace *pair,float t){
    memset(x,0,sizeof *x);
    for(int i=0;i<2;i++){
        setupLinks(x->body+i,pair->width[i],pair->height[i]);
        x->body[i].routed=pair->level!=0;
    }
    x->swing[0]=!pair->mirror;
    x->swing[1]=pair->mirror;
    const float dt=1.f/240;
    int first=0;
    if(pair->level&&t>0){
        // Keep only exact 24-tick boundaries. Partial video frames must
        // never seed the next integration (especially at 25 fps).
        static Exchange saved[35];
        static Brace key;
        static int last;
        if(!sameTrial(pair,&key)){last=0;key=*pair;saved[0]=*x;}
        int index=minI(34,(int)(t*10));
        while(index>0&&index*24*dt>t)index--;
        while(last<index){
            *x=saved[last];
            for(int k=last*24;k<(last+1)*24;k++)advance(x,pair,k*dt,dt);
            saved[++last]=*x;
        }
        *x=saved[index];first=index*24;
    }
    for(int k=first;k*dt<t;k++)
        advance(x,pair,k*dt,pair->level&&t>=(k+1)*dt?dt:clamp(t-k*dt,0,dt));
    float end=pair->level?1:1-ramp(2.35f,3.15f,t);
    BraceState *q=&x->state;
    q->travel*=end;q->drop*=end;q->back*=end;q->give*=end;q->time=t;
}
// Pose capture, the two actors, the inspector and the renderer ask for
// the same small set of samples. Cache values by all inputs, never by
// object address or traversal order.
const Exchange *exchangeAt(const Brace *p,float time){
    typedef struct {Brace pair;Exchange sample;int valid;} Entry;
    static Entry cache[128];
    static int cursor;
    time=clamp(time,-.60f,BRACE_SECONDS-.60f);
    for(int i=0;i<COUNT(cache);i++){
        const Entry *e=cache+i;
        const Brace *a=&e->pair;
        if(e->valid&&time==e->sample.state.time&&sameTrial(a,p))
            return &e->sample;
    }
    Entry *e=cache+cursor;cursor=(cursor+1)%COUNT(cache);
    integrate(&e->sample,p,time);
    e->pair=*p;e->valid=1;
    return &e->sample;
}
BraceState braceAt(const Brace *pair,float seconds){
    return exchangeAt(pair,seconds-.60f)->state;
}
static MusclePair activity(const Motor *motor,float fade){
    if(motor->path[0].length)
        return (MusclePair){motor->path[0].belly*fade,motor->path[1].belly*fade};
    float spill=.18f*(absValue(motor->positive.y-motor->negative.y)+
        absValue(motor->positive.z-motor->negative.z));
    return (MusclePair){fade*clamp(motor->positive.x+spill,0,1),fade*clamp(motor->negative.x+spill,0,1)};
}
void bracePosture(BodyMotion *m,const BraceState *s,const Brace *p,int helper){
    float t=s->time;
    const Exchange *x=exchangeAt(p,t);
    const LinkSystem *links=x->body+helper;
    float settle=1-ramp(2.35f,3.15f,t);
    m->twist=links->angle[THORAX].z*settle;
    m->pelvis=links->angle[HIP_RING].z*settle;
    m->driven=p->assist;
    m->pelvicRoll=clamp(links->angle[HIP_RING].y,-.14f,.14f)*settle;
    m->roll=clamp(links->angle[THORAX].y,-.24f,.24f)*settle;
    m->headPitch=.43f*links->angle[NECK].x*settle;
    m->neckYaw=.58f*(links->angle[NECK].z-links->angle[THORAX].z)*settle;
    for(int i=0;i<2;i++){
        Vec thigh=links->angle[FEMUR_L+i],shin=links->angle[TIBIA_L+i];
        m->kneeTurn[i]=(.63f*thigh.z+.37f*shin.z-.45f*(thigh.y-shin.y))*settle;
        m->limb[i][0]=activity(links->muscle+SHOULDER_L+i,settle);
        m->limb[i][1]=activity(links->muscle+ELBOW_L+i,settle);
        m->limb[i][2]=activity(links->muscle+FEMUR_L+i,settle);
        m->limb[i][3]=activity(links->muscle+TIBIA_L+i,settle);
        m->leg[i].thighDrive=motorLevel(links->muscle+FEMUR_L+i)*settle;
        m->leg[i].calfDrive=motorLevel(links->muscle+TIBIA_L+i)*settle;
        if(p->level){
            MusclePair elbow=m->limb[i][1],shoulder=m->limb[i][0];
            m->limb[i][0]=(MusclePair){.38f*shoulder.front+.62f*elbow.front,.38f*shoulder.back+.62f*elbow.back};
            m->limb[i][1]=activity(links->muscle+WRIST_L+i,settle);
            MusclePair a=m->limb[i][2],b=m->limb[i][3];
            m->leg[i].thighDrive=.32f*(a.front+a.back)+.55f*b.front;
            m->leg[i].calfDrive=.6f*b.back+.21f*b.front;
        }
    }
    if(!helper&&p->level){recoverPose(m,x,p);return;}
    float engage=helper?s->reach:directed(p)?clamp(6*s->drop+3.4f*(s->travel<0?-s->travel:s->travel),0,1):clamp(s->travel*3.6f,0,1);
    float stress=clamp(s->normal/150,0,1);
    float shift=helper?-s->back:s->travel;
    float squat=helper?.064f*engage+s->give+.48f*s->back:s->drop;
    if(helper){
        // Lower a taller helper at the hips, keeping the palms within
        // the arm span even as the supported knees flex after contact.
        float mismatch=(p->height[1]-p->height[0])/p->height[1];
        squat+=engage*clamp(.068f+1.26f*mismatch,-.051f,.26f);
        shift+=(directed(p)?.216f:p->event?.059f:.031f)*engage;
    }
    m->lean=helper?(directed(p)?.32f:.14f)*engage-.76f*s->back:1.36f*shift;
    if(helper&&(oblique(p)||(p->level&&p->event!=PARTNER_PULL))){
        // Follow the receding side of the chest from the hips. The
        // pushing hand must stay within the reach of a flexed arm.
        float turn=absValue(x->body[0].angle[THORAX].z+x->body[1].angle[THORAX].z);
        float reach=engage*clamp(.18f*turn+.57f*(s->back-s->travel),0,.144f);
        shift+=reach;
        m->lean+=1.82f*reach;
    }
    if(p->event==PARTNER_PULL&&!p->level){
        float draw=ramp(.49f,.91f,t)*(1-ramp(1.1f,1.53f,t));
        if(!helper)draw*=clamp(-s->impulse/15,0,1);
        shift+=(helper?-.086f:.038f)*draw;
        m->lean+=(helper?-.19f:.13f)*draw;
    }
    // The dynamic joint angles describe deviations from the intended
    // stance. Shift the pelvis under the shoulder line during recovery.
    float pitch=clamp(links->angle[THORAX].x,-.35f,.35f)*settle;
    float preload=motorLevel(links->muscle+HIP_RING)*settle;
    m->lean-=pitch;
    if(!helper&&directed(p)){
        squat+=.083f*preload;
        m->lean+=.12f*preload;
    }
    m->center.x+=settle*x->sideShift[helper]-.26f*m->roll;
    if(p->level&&helper){
        // The struck shoulder recedes laterally during an oblique hit.
        // Move the helper's supporting trunk with the reach, not the bones.
        float follow=engage*clamp(.93f*absValue(x->balance.center.x),0,.085f);
        m->center.x-=engage*clamp(x->balance.center.x+x->sideShift[helper],-.143f,.143f);
        if(p->event==PARTNER_PULL){
            float pull=ramp(.37f,.69f,t)*(1-ramp(.80f,1.29f,t));
            shift-=.147f*pull;
            m->lean-=.42f*pull;
        }else if(p->event==OFF_AXIS_HIT){
            shift+=follow;
            m->lean+=1.72f*follow;
        }
    }
    m->center.y=shift-.419f*m->lean/root(1+m->lean*m->lean)-.074f*pitch;
    m->center.z-=squat;
    m->effort=clamp(.68f*engage+.32f*stress+.55f*preload,0,1);
    m->bank=(helper?-.044f:.086f)*engage+.44f*links->angle[NECK].y*settle;
    m->rightSupport=.5f;
    m->pressure=mixV(m->leg[0].sole,m->leg[1].sole,.5f);
    if(!s->liftOff[helper])return;
    int foot=x->swing[helper];
    float stepSide=foot?1.f:-1.f;
    float direction=directed(p)?(p->event==PARTNER_PULL?1.f:-1.f):(helper?-1.f:1.f);
    float start=s->liftOff[helper],land=s->plant[helper];
    float lift=ramp(start,land,t),home=ramp(helper?1.60f:1.85f,helper?2.12f:2.43f,t);
    float u=lift-home;
    LegPose *leg=&m->leg[foot];
    leg->flight=4*u*(1-u);
    leg->sole.y+=direction*s->step[helper]*u;
    leg->sole.x+=stepSide*(.046f+(oblique(p)?.32f*s->step[helper]:0))*u;
    if(p->event)leg->yaw-=stepSide*7*u;
    leg->sole.z=.083f*leg->flight;
    m->center.x-=stepSide*(.041f*leg->flight-.026f*u);
    m->center.z-=.017f*leg->flight;
    BOOL swing=(lift>0&&lift<1)||(home>0&&home<1);
    float share=clamp(s->capture[helper]/s->step[helper],0,1);
    m->rightSupport=.5f-stepSide*(swing?.5f:-.33f*share*u);
    m->pressure=mixV(m->leg[0].sole,m->leg[1].sole,m->rightSupport);
}

// Compare every substep, including the interval between output frames.
// Both takes receive the same force. Its lever arm can change with posture.
static BOOL matchedTrials(void){
    static Exchange trial[2];
    Brace pair={{1,.95f},{1,.91f},1};
    Vec high[2]={0};
    BOOL lifted[2]={0};
    const float dt=1.f/240;
    for(int i=0;i<2;i++)integrate(trial+i,&pair,0);
    for(int k=0;k<816;k++){
        float t=k*dt;
        for(int i=0;i<2;i++){
            Exchange *x=trial+i;
            pair.event=i?PREPARED_PUSH:OBLIQUE_PUSH;
            advance(x,&pair,t,dt);
            const LinkSystem *s=x->body;
            Vec a=s->angle[THORAX];
            if(a.x>high[i].x)high[i].x=a.x;
            if(a.y>high[i].y)high[i].y=a.y;
            if(-a.z>high[i].z)high[i].z=-a.z;
            float drive=motorLevel(s->muscle+THORAX);
            if(k==99&&(i?drive<.4f:drive!=0))return FALSE;
            if(k==136&&drive<=0)return FALSE;
            if(x->defect>.0001f)return FALSE;
            float u=swingPhase(&x->state,0,t);
            if(u>0&&u<1){
                Vec sole=s->ankle[x->swing[0]];
                if(dot(sole,sole)>0)return FALSE;
                lifted[i]=TRUE;
            }
            if(k==815&&(!lifted[i]||dot(a,a)>.0001f||drive>.01f))return FALSE;
        }
        const Exchange *a=trial,*b=a+1;
        if(a->force!=b->force||a->lateral!=b->lateral||a->state.friction!=b->state.friction)return FALSE;
    }
    return high[0].x>.18f&&high[0].y>.04f&&high[0].z>.12f&&
        high[1].x<.8f*high[0].x&&high[1].y<.8f*high[0].y&&high[1].z<.8f*high[0].z;
}
BOOL braceDynamicsTests(void){
    if(!responseTests()||!matchedTrials()||!recoveryTests())return FALSE;
    BraceState momentum={0};
    transfer(&momentum,76,57,7.1f,2.5f,FALSE);
    float x=momentum.velocity*76*.68f+momentum.recoil*57*.74f;
    float y=momentum.down*76*.53f+momentum.giveRate*57*.59f;
    if(x*x+y*y>1e-10f||momentum.recoil<=0||momentum.down>=0)return FALSE;
    Brace pair={{1,.95f},{1,.91f},1},solo=pair;solo.assist=0;
    Brace satin=pair;satin.slick=1;
    Brace push=pair;push.event=PARTNER_PUSH;
    Brace flipped=push;flipped.mirror=1;
    Brace pull=pair;pull.event=PARTNER_PULL;
    Brace slippery=pull;slippery.slick=1;
    const Exchange *strike=exchangeAt(&push,.88f);
    int foot=strike->swing[0];
    if(strike->body[0].angle[THORAX].z>-.09f||strike->hand[1].normal<=strike->hand[0].normal||
        strike->state.travel>=0)return FALSE;
    strike=exchangeAt(&flipped,.88f);
    if(strike->body[0].angle[THORAX].z<.09f||foot==strike->swing[0]||
        strike->hand[1].normal>=strike->hand[0].normal)return FALSE;
    float weak=-exchangeAt(&slippery,.88f)->state.impulse;
    const Exchange *draw=exchangeAt(&pull,.88f);
    if(draw->body[0].angle[THORAX].z<.06f||draw->state.travel<=0||-draw->state.impulse<3*weak)return FALSE;
    for(int i=0;i<2;i++){
        const LinkSystem *s=exchangeAt(&pull,3.4f)->body+i;
        float spin=totalSpin(s);
        if(spin*spin>.001f||dot(s->angle[THORAX],s->angle[THORAX])>.0001f)return FALSE;
    }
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
