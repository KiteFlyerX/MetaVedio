#include "skid.h"
#include "motion.h"
#include "cargo.h"
#include "drama.h"
#include "team.h"
#include "brace.h"
#include "forward.h"
#include "walk.h"

// Work in path distance, not elapsed wall time. At any frame both targets
// can be recovered from the authored keys, even after a cut or reverse seek.
typedef struct {
    const Object *object;
    const Beat *beat;
    const Route *route;
    int first,last;
    float distance[KEYS],phase[KEYS],length,progress,amplitude,seatLead,run;
    int intervals;
} Path;
static float smooth(float t){
    t=clamp(t,0,1);
    return t*t*(3-2*t);
}
static float absF(float x){return x<0?-x:x;}
float seatWeight(const Beat *transition,int frame){
    float t=(float)(frame-transition->first)/(transition->last-transition->first);
    return smooth(transition->action==STAND_UP?1-t/.45f:(t-.60f)/.40f);
}
static float angle(float x){
    while(x>180)x-=360;
    while(x< -180)x+=360;
    return x;
}
static float horizontal(Vec a,Vec b){
    Vec d=sub(a,b);
    return root(d.x*d.x+d.y*d.y);
}
static BOOL moving(const Key *key){
    return !key[0].hold&&horizontal(key[0].pose.position,key[1].pose.position)>.0001f;
}
// Deliberate holds and instantaneous cuts start new runs, so a foot never
// tries to reach across a teleport or stays suspended during a pause.
static void keyedPath(Path *path,int frame){
    const Object *o=path->object;
    int j=0;
    while(j+1<o->count&&frame>=o->keys[j+1].frame)j++;
    if(j+1>=o->count||frame<o->keys[j].frame||!moving(o->keys+j))return;
    int start=j,end=j+1;
    while(start>0&&moving(o->keys+start-1))start--;
    while(end+1<o->count&&moving(o->keys+end))end++;
    path->first=start;path->last=end;
    for(int i=start;i<end;i++){
        const Key *a=o->keys+i;
        float d=horizontal(a[0].pose.position,a[1].pose.position);
        path->length+=d;
        path->distance[i+1]=path->length;
        if(i==j)path->progress=path->distance[i]+d*(frame-a[0].frame)/(a[1].frame-a[0].frame);
    }
    path->progress/=path->length;
}
// Pace may change within a take. Keep the footprint lattice fixed over
// the run and vary the duration of stance instead. Never sample through
// a held key or an instantaneous cut.
static float pace(const Path *path,int frame,int fps){
    const Object *o=path->object;
    int window=maxI(1,(fps+6)/12);
    float metres;
    if(path->beat){
        if(path->beat->action!=APPROACH)return 0;
        metres=path->length*(walkProgress(path->beat,frame+window)-walkProgress(path->beat,frame-window));
    }else{
        metres=0;
        for(int i=path->first;i<path->last;i++){
            int a=o->keys[i].frame,b=o->keys[i+1].frame;
            int span=minI(frame+window,b)-maxI(frame-window,a);
            if(span>0&&b>a)metres+=(path->distance[i+1]-path->distance[i])*span/(b-a);
        }
    }
    float speed=metres*fps/(2*window*o->size.y);
    return smooth((speed-1.85f)/.85f);
}
// Short, slow steps and a longer airborne stride. Build a single distance
// to step-phase map for the entire uninterrupted take. Rounding a stride
// count from instantaneous speed would move already planted feet.
static float stepLength(float speed){
    return .45f+.17f*smooth((speed-.28f)/1.04f)+.34f*smooth((speed-1.55f)/1.13f);
}
static float planSteps(Path *path,int fps){
    const Object *o=path->object;
    float metres=path->length/o->size.y;
    float count;
    if(path->beat){
        const Beat *b=path->beat;
        float speed=metres*fps/(b->last-b->first);
        count=metres/(b->action==APPROACH?stepLength(speed):.61f);
    }else{
        int first=path->first,last=path->last;
        float pos=path->progress*path->length,at=0;
        for(int i=first;i<last;i++){
            float span=path->distance[i+1]-path->distance[i];
            float length=span/o->size.y;
            float speed=length*fps/(o->keys[i+1].frame-o->keys[i].frame);
            float steps=length/stepLength(speed);
            path->phase[i+1]=path->phase[i]+steps;
            at+=steps*clamp((pos-path->distance[i])/span,0,1);
        }
        count=path->phase[last];
        path->progress=at/count;
    }
    path->intervals=maxI(1,(int)(count+.5f));
    if(count>1.10f*path->intervals)path->intervals++;
    return metres/path->intervals;
}
static float footprintDistance(const Path *path,int i){
    float fraction=(float)i/path->intervals;
    if(path->beat||!i||i==path->intervals)return fraction;
    float phase=fraction*path->phase[path->last];
    int j=path->first;
    while(j+1<path->last&&path->phase[j+1]<phase)j++;
    float t=(phase-path->phase[j])/(path->phase[j+1]-path->phase[j]);
    return (path->distance[j]+t*(path->distance[j+1]-path->distance[j]))/path->length;
}
static Pose samplePath(const Path *path,float u){
    const Object *o=path->object;
    const Beat *b=path->beat;
    if(b){
        Pose p=routeSample(b,path->route,u,u,NULL);
        if(u<=0)p=b->from;
        if(u>=1)p=b->to;
        // Walk up to the standing point in front of the cushion.
        // Preserve this offset through the entire weight transfer.
        if(b->action==SIT_DOWN||b->action==STAND_UP){
            BOOL sit=b->action==SIT_DOWN;
            float w=sit?u:1-u;
            p.position=add(p.position,turn(vec(0,path->seatLead*w,0),sit?b->to.angle:b->from.angle));
        }
        return p;
    }
    int j=path->first;
    float at=u*path->length;
    while(j+1<path->last&&path->distance[j+1]<at)j++;
    float t=clamp((at-path->distance[j])/(path->distance[j+1]-path->distance[j]),0,1);
    const Pose a=o->keys[j].pose,c=o->keys[j+1].pose;
    return (Pose){mixV(a.position,c.position,t),a.angle+t*angle(c.angle-a.angle),0};
}
static Vec local(const Object *o,Pose pose,Vec point,float height){
    Vec q=turn(sub(point,pose.position),-pose.angle);
    return vec(q.x/o->size.x,q.y/o->size.y,q.z/(o->size.z*height));
}
typedef struct {Vec point;float yaw;} Plant;
static Plant footprint(const Path *path,int index,float k,float width){
    int i=limit(index,0,path->intervals);
    Pose p=samplePath(path,footprintDistance(path,i));
    const Object *o=path->object;
    BOOL rest=i==0||i==path->intervals;
    Vec offset=vec(k*width*(rest?.105f:.085f)*o->size.x,rest?k*.045f*o->size.y:0,0);
    return (Plant){add(p.position,turn(offset,p.angle)),p.angle};
}
// Roll around heel or forefoot without allowing the sole below the support
// plane. The ankle is a point on this rotating shoe, not its rotation axis.
static void rollFoot(LegPose *leg,float width){
    float a=leg->pitch,cs=cosine(a),sn=sine(a);
    float edge=(a>0?-.069f:.201f)*width;
    Vec heel=vec(0,edge*(1-cs),-edge*sn);
    leg->sole=add(leg->sole,turn(heel,leg->yaw));
    float height=.092f-.7f*leg->cushion[0]-.15f*(leg->cushion[1]+leg->cushion[2]);
    leg->ankle=add(leg->sole,turn(vec(0,-height*sn,height*cs),leg->yaw));
}
static void step(const Path *path,Pose pose,int j,float width,float height,LegPose *leg){
    float s=path->progress*path->intervals,k=j?1.f:-1.f;
    // Contact centres alternate. A short double-support interval separates
    // lift-off from heel strike. First/last swings start/end in a rest pose.
    int a=(int)s;
    if((a&1)==j)a--;
    float reach=.55f-.206f*path->run;
    float begin=a<0?0:a+reach;
    float end=a+2>path->intervals?(float)path->intervals:a+2-reach;
    float t=clamp((s-begin)/(end-begin),0,1);
    Plant from=footprint(path,a,k,width),to=footprint(path,a+2,k,width);
    float blend=smooth(t);
    Vec ground=t==0?from.point:t==1?to.point:mixV(from.point,to.point,blend);
    leg->sole=local(path->object,pose,ground,height);
    leg->yaw=angle(from.yaw+blend*angle(to.yaw-from.yaw)-pose.angle);
    float heel=(.225f-.15f*path->run)*path->amplitude;
    float toe=(.37f+.12f*path->run)*path->amplitude;
    if(t>0&&t<1){
        float arc=sine(PI*t);
        float weight=arc*arc*path->amplitude;
        float shortStep=a<0||a+2>path->intervals?.73f:1;
        leg->flight=weight*shortStep;
        // The trailing heel rises early. Clear the floor through the
        // forward swing and dorsiflex before the next heel strike.
        leg->sole.z+=(.049f+.098f*path->run)*leg->flight*(1.38f-.76f*t);
        leg->sole.x+=.016f*k*leg->flight;
        float release=a<0?0:-toe;
        float landing=a+2>path->intervals?0:heel;
        leg->pitch=release*(1-smooth(t/.62f))+landing*smooth((t-.54f)/.46f)
            -(.15f+.47f*path->run)*leg->flight*(1-smooth((t-.27f)/.47f));
    }else{
        float centre=t==0?(float)a:a+2.f;
        float phase=clamp(.5f+.5f*(s-centre)/reach,0,1);
        leg->stancePhase=phase;
        if(centre>0)leg->pitch=heel*(1-smooth(phase/.23f));
        if(centre<path->intervals)leg->pitch-=toe*smooth((phase-.63f)/.37f);
        // Two weight peaks for walking, one compliant landing for
        // running. Both vanish continuously at the contact boundary.
        float walking=smooth(phase/.10f)*smooth((1-phase)/.10f)*(1-.16f*cosine(4*PI*phase));
        float running=2.23f*sine(PI*phase);
        leg->reaction=walking+(running-walking)*path->run;
    }
}
static void footPressure(BodyMotion *m,float width,float ramp){
    m->walking=1;
    float total=m->leg[0].reaction+m->leg[1].reaction;
    float divisor=total>.00001f?total:1;
    m->rightSupport=total>.00001f?m->leg[1].reaction/divisor:.5f;
    Vec pressure={0};
    for(int j=0;j<2;j++){
        LegPose *l=m->leg+j;
        if(l->flight)continue;
        float t=l->stancePhase;
        // Share the double-support load instead of counting the body twice.
        float single=clamp(total,.7f,1.18f);
        float dynamic=single+m->run*(total-single);
        float weight=l->reaction/divisor;
        l->reaction=weight*(1+ramp*(dynamic-1));
        float fore=smooth((t-.09f)/.53f),tip=smooth((t-.62f)/.29f);
        float medial=.5f+(j?-1.f:1.f)*(.28f*t-.08f);
        float pad=.0052f*l->reaction;
        l->cushion[0]=pad*(1-fore);
        l->cushion[1]=pad*fore*(1-tip)*medial;
        l->cushion[2]=pad*fore*(1-tip)*(1-medial);
        l->cushion[3]=pad*tip;
        float y=l->pitch>0?-.069f:l->pitch<0?.201f:-.044f+.145f*fore;
        Vec at=add(l->sole,turn(vec((medial-.5f)*.068f*width,y*width,0),l->yaw));
        pressure=add(pressure,mul(at,weight));
    }
    if(total>.00001f)m->pressure=pressure;
}
void solveKnee(LegPose *leg,float poleYaw){
    const float length=.455f;
    Vec axis=sub(leg->ankle,leg->hip),n=unit(axis);
    Vec pole=turn(vec(0,1,0),.42f*leg->yaw+poleYaw/DEG);
    Vec bend=unit(sub(pole,mul(n,dot(pole,n))));
    float d=root(clamp(length*length-.25f*dot(axis,axis),0,length*length));
    leg->knee=add(mixV(leg->hip,leg->ankle,.5f),mul(bend,d));
}
// A small adjustment of the pelvis precedes the two-link solve. This
// avoids a knee snapping straight and a stretched thigh at double support.
static void solveLegs(BodyMotion *m,float width,float rotation){
    const float reach=.909f;
    for(int j=0;j<2;j++){
        float k=j?1.f:-1.f;
        LegPose *leg=m->leg+j;
        rollFoot(leg,width);
        float offset=.084f*k*width;
        Vec joint=vec(offset*cosine(m->pelvicRoll),offset*rotation,-offset*sine(m->pelvicRoll));
        leg->hip=add(m->center,turn(joint,m->pelvis/DEG));
        float span=horizontal(leg->hip,leg->ankle);
        float cap=leg->ankle.z+root(clamp(reach*reach-span*span,.04f,1))-joint.z;
        if(m->center.z>cap)m->center.z=cap;
    }
    for(int j=0;j<2;j++){
        LegPose *leg=m->leg+j;
        leg->hip.z=m->center.z-.084f*(j?1:-1)*width*sine(m->pelvicRoll);
        solveKnee(leg,m->kneeTurn[j]);
    }
}
static void pivot(BodyMotion *m,const Beat *b,Pose pose,float width,float u){
    float delta=angle(b->to.angle-b->from.angle);
    float weight=clamp(absF(delta)/60,0,1);
    for(int j=0;j<2;j++){
        LegPose *leg=m->leg+j;
        float k=j?1.f:-1.f;
        float t=clamp(2*u-(k*delta<0?0:1),0,1);
        float lift=sine(PI*t);
        leg->flight=lift*lift*weight;
        leg->yaw=angle(b->from.angle+delta*smooth(t)-pose.angle);
        leg->sole=turn(vec(k*width*(.105f+.016f*leg->flight),.045f*k,.039f*leg->flight),leg->yaw);
    }
    float balance=m->leg[0].flight-m->leg[1].flight;
    m->center.x+=.026f*balance;
    m->center.z-=.014f*weight*sine(PI*u);
    m->bank=-.021f*balance;
}
// Static equivalent of trunk, legs and outstretched arms around the ankles.
// Hand force already includes vertical acceleration. Move the pelvis to
// keep the resultant between the two feet, without dragging either shoe.
static void balance(BodyMotion *m,float width,float height){
    const LoadPose *p=&m->load;
    float kg=72.f*width*width*height;
    float body=kg*9.81f,total=body+p->force;
    float slope=p->lean/root(1+p->lean*p->lean);
    float hands=p->kind==LIFT_CRATE?.10f:.05f;
    float lever=sharedGrip(p)?p->prop.y-RAIL_Y:p->prop.y;
    float front=.172f*slope+hands*lever*p->reach+.027f*p->squat;
    float lateral=p->kind==LIFT_CRATE?0:.012f*p->reach;
    float aimY=.088f*p->reach-.038f*p->lift;
    float aimX=-.009f+.026f*p->reach*(p->kind!=LIFT_CRATE);
    // A fraction of leg mass stays with the planted shins and feet.
    float movable=.84f-hands*p->reach;
    m->center.x=clamp((aimX*total-body*lateral-p->force*p->prop.x)/(body*movable),-.056f,.056f);
    m->center.y=clamp((aimY*total-body*front-p->force*lever)/(body*movable),-.153f,.045f);
    m->center.z-=.183f*p->squat;
    if(sharedGrip(p)){
        // A floor grasp needs deep hip and knee flexion. Keep shoulder
        // height relative to the physical rail, even on a tall performer.
        float crouch=clamp(p->squat-.06f*p->effort-.06f*p->lift,0,1);
        m->center.z=.994f-(.822f-.195f/height)*crouch-.049f*p->effort;
        m->center.z-=.094f*clamp((height-1)/.14f,0,1)*p->lift;
        m->center.y=clamp(m->center.y-.036f*crouch,-.13f-.068f*crouch,.025f);
    }
    m->lean=p->lean;m->twist=p->twist;
    m->bank=-.041f*p->effort*(p->kind!=LIFT_CRATE);
    m->pressure=vec(((m->center.x*movable+lateral)*body+p->force*p->prop.x)/total,
        ((m->center.y*movable+front)*body+p->force*lever)/total,0);
    m->rightSupport=.5f+m->pressure.x/(.210f*width);
}
static void kneeling(BodyMotion *m,float width){
    const Protection *g=&m->load.protect;
    float k=g->kneel;
    if(g->helper){
        m->center.y+=.09f*g->join;
        m->center.z-=.017f*(-g->shared/120);
    }
    if(!k)return;
    // At the kneeling limit, construct a triangle from hip to pad and
    // back to the elevated ankle. Invert rollFoot so the toe, not the
    // heel, comes down first. The other sole stays in its world frame.
    float side=(float)g->side,pitch=-1.115f;
    float pad=.059f*width-clamp(g->kneeForce/107000,0,.004f);
    float toe=.201f*width,sn=sine(pitch),cs=cosine(pitch);
    float ankle=-toe*sn+.092f*cs;
    // Preserve clearance between the seat and the folded shin, including
    // the transient lift as the toe rolls onto its support point.
    float seat=clamp(ankle+.159f*width,.325f,.416f);
    Vec pelvis=vec(.057f*side,-.114f,seat);
    float d=pelvis.z-pad,h=ankle-pad;
    float kneeY=pelvis.y+root(.455f*.455f-d*d);
    float ankleY=kneeY-root(.455f*.455f-h*h);
    Vec sole=vec(pelvis.x+side*.084f*width,ankleY-toe*(1-cs)+.092f*sn,0);
    LegPose *leg=m->leg+(g->side>0);
    leg->sole=mixV(leg->sole,sole,k);
    leg->pitch=pitch*k;
    leg->flight=4*k*(1-k);
    leg->sole.z+=.031f*leg->flight;
    m->center=mixV(m->center,pelvis,k);
    m->center.z+=.021f*leg->flight;
    m->rightSupport+=k*((g->side<0)-m->rightSupport);
    m->pressure=mixV(m->pressure,m->leg[g->side<0].sole,k);
}
static void carrySteps(BodyMotion *m){
    LoadPose *p=&m->load;
    float transfer=p->stance;
    for(int j=0;j<2;j++){
        LegPose *leg=m->leg+j;
        if(p->footTurn[j]){
            leg->yaw+=p->footTurn[j];
            leg->sole=turn(leg->sole,p->footTurn[j]);
        }
        leg->sole=add(leg->sole,p->footShift[j]);
        leg->flight=clamp(j?-transfer:transfer,0,1);
        leg->sole.z+=.053f*leg->flight;
    }
    m->rightSupport+=absF(transfer)*((transfer>0)-m->rightSupport);
    m->pressure=mixV(m->pressure,m->leg[transfer>0].sole,absF(transfer));
    m->center.x+=.049f*transfer-clamp(p->reaction.x*.00048f,-.024f,.024f);
    m->center.y+=.022f*transfer-clamp(p->reaction.y*.00048f,-.021f,.021f);
    m->center.x+=.039f*p->slip*p->reach-.029f*p->recoil;
    m->bank=-.032f*transfer+.00054f*p->reaction.x-.093f*p->slip*p->reach;
    m->center.x+=p->sway;
    m->bank+=p->brace;
    m->twist=p->twist+.023f*transfer;
    m->effort=p->effort;
}
static void reactivePose(BodyMotion *m,const BalanceFrame *a,float width,float height,Pose rootPose,const WalkFrame *walk){
    Vec mark=rootPose.position;
    float yaw=-rootPose.angle;
    m->center=turn(sub(a->com,mark),yaw);
    m->center.x-=.009f;
    m->center.z/=height;
    m->lean=-a->trunk.x;m->roll=a->trunk.y;m->twist=a->trunk.z;
    m->pelvis=a->hip.z;m->pelvicRoll=a->hip.y;
    m->headPitch=a->head.x-a->trunk.x;m->neckYaw=a->head.z-a->trunk.z;
    m->bank=a->head.y-a->trunk.y;
    m->driven=m->recruited=m->walking=1;
    m->effort=a->response;m->pressure=turn(sub(a->pressure,mark),yaw);
    if(walk){
        Vec tilt=turn(a->trunk,yaw);
        float travel=walk->travel;
        float speed=horizontal(a->velocity,vec(0,0,0));
        float stride=turn(sub(a->foot[0],a->foot[1]),yaw).y+.09f;
        m->lean=-tilt.x+.048f*speed;
        m->roll=tilt.y+.042f*turn(a->velocity,yaw).x;
        m->twist-=.15f*stride*travel;
        m->pelvis+=.13f*stride*travel;
        m->pelvicRoll+=.034f*travel*(a->load[1]-a->load[0])/a->force.z;
        m->effort=clamp(a->response+.65f*travel,0,1);
    }
    m->rightSupport=a->load[1]/clamp(a->force.z,1,10000);
    for(int k=0;k<2;k++){
        float side=k?1.f:-1.f;
        LegPose *leg=m->leg+k;
        leg->sole=turn(sub(a->foot[k],mark),yaw);leg->sole.z/=height;
        if(walk)leg->yaw=walkAngle(walk->yaw[k]+yaw);
        leg->flight=a->lift[k];leg->reaction=a->load[k]/(9.81f*a->mass);
        // rollFoot expects a point on the ground. The simulation already
        // supplies the centre of the tilted sole in the air.
        leg->pitch=a->pitch[k];
        float edge=(leg->pitch>0?-.069f:.201f)*width;
        leg->sole=sub(leg->sole,turn(vec(0,edge*(1-cosine(leg->pitch)),-edge*sine(leg->pitch)),leg->yaw));
        float fore=clamp(((m->pressure.y-leg->sole.y)/width+.06f)/.219f,0,1);
        float pad=.0042f*leg->reaction;
        leg->stancePhase=fore;
        leg->cushion[0]=pad*(1-fore);
        leg->cushion[1]=leg->cushion[2]=pad*fore*.5f;
        const TensilePath *p=a->field.bank[k].path;
        MusclePair *tone=m->limb[k];
        tone[SOFT_UPPER]=(MusclePair){p[LONG_BICEPS].belly,p[LONG_TRICEPS].belly};
        tone[SOFT_FOREARM]=(MusclePair){p[BRACHIALIS].belly,.26f*a->response};
        tone[SOFT_THIGH]=(MusclePair){.63f*p[VASTI].belly+.37f*p[RECTUS_FEMORIS].belly,p[HAMSTRINGS].belly};
        tone[SOFT_CALF]=(MusclePair){p[TIBIALIS].belly,.42f*p[SOLEUS].belly+.58f*p[GASTROCNEMIUS].belly};
        leg->thighDrive=tone[SOFT_THIGH].front;leg->calfDrive=tone[SOFT_CALF].back;
        Vec action=a->recruit[k];
        m->shoulderLift[k]=a->arm[k].x-a->trunk.x+.92f*action.x+.37f*a->response;
        m->elbowFlex[k]=a->elbow[k].x-a->arm[k].x+.51f*action.z+.37f*a->response;
        m->abduction[k]=clamp(1.24f*a->response+side*(action.y+a->trunk.y-a->arm[k].y),0,1.72f);
    }
    solveLegs(m,width,0);
}
BodyMotion bodyMotion(const Object *o,Pose pose,const Beat *beat,const Route *route,
    int frame,int fps,float width,float height,float seated,float cushion){
    BodyMotion m={0};
    Path path={o};
    float seatZ=clamp(cushion/(height*o->size.z)+.115f,.42f,.88f);
    m.center=vec(-.009f,0,.994f+seated*(seatZ-.994f));
    BOOL team=teamMember(beat,route,o->id);
    BOOL own=beat&&(beat->actor==o->id||team)&&beat->last>beat->first;
    if(own&&beat->action==STEADY_SELF){
        const BalanceFrame *a=balanceAt(beat,route,frame,fps,width,height);
        Pose rootPose={0};
        if(frame>=beat->last)rootPose.position=mixV(a->foot[0],a->foot[1],.5f);
        reactivePose(&m,a,width,height,rootPose,NULL);
        return m;
    }
    if(own&&beat->action==WALK_TO){
        const WalkFrame *f=walkAt(&route->walk,frame-beat->first);
        Pose rootPose={turn(sub(pose.position,beat->from.position),-beat->from.angle),pose.angle-beat->from.angle,0};
        reactivePose(&m,&f->body,width,height,rootPose,f);
        return m;
    }
    BOOL sit=own&&beat->action==SIT_DOWN,rise=own&&beat->action==STAND_UP;
    float lead=.30f;
    float time=own?clamp((float)(frame-beat->first)/(beat->last-beat->first),0,1):0;
    float transfer=0;
    if(sit||rise||(own&&beat->action==APPROACH)){
        path.beat=beat;path.route=route;
        path.progress=walkProgress(beat,frame);
        path.seatLead=lead*o->size.y;
        Vec last=samplePath(&path,0).position;
        for(int i=0;i<=route->count;i++){
            Vec next=i<route->count?route->via[i]:samplePath(&path,1).position;
            path.length+=horizontal(last,next);last=next;
        }
        if(sit||rise)transfer=sit?path.progress:1-path.progress;
    }else if(seated>0)transfer=1;
    else if(o->walk&&o->count>=2)keyedPath(&path,frame);
    if(transfer>0){
        Vec shift=vec(0,lead*transfer,0);
        if(own&&(sit||rise))shift=turn(shift,(sit?beat->to.angle:beat->from.angle)-pose.angle);
        m.center=add(m.center,mul(shift,1-seated));
        float loading=4*seated*(1-seated);
        m.lean=loading*(.18f+.19f*seated);
        m.center.y+=.035f*loading;
    }
    for(int j=0;j<2;j++){
        float k=j?1.f:-1.f;
        m.leg[j].sole=vec(.105f*k*width,.045f*k+lead*transfer,0);
    }
    float rotation=0;
    if(skidPeer(beat,route,o->id)){
        Skid s=skidAt(route,skidTime(route,beatPhase(beat,frame)));
        skidBody(&m,route,&s,TRUE);
    }else if(braceMember(beat,o->id)){
        BraceState q=braceAt(&route->brace,(float)(frame-beat->first)/fps);
        bracePosture(&m,&q,&route->brace,beat->target==o->id);
    }else if(own&&(lifting(beat->action)||beat->action==HAUL||team)){
        m.load=team?teamLoad(beat,route,beat->actor!=o->id,time):actionLoad(beat,route,frame,fps);
        if(m.load.kind)balance(&m,width,height);
        if(m.load.haul)carrySteps(&m);
        if(m.load.protect.side)kneeling(&m,width);
        if(beat->action==HAUL&&skidding(route)){
            Skid s=skidAt(route,skidTime(route,time));
            skidBody(&m,route,&s,FALSE);
        }
    }else if(own&&beat->action==FACE_ACTOR){
        pivot(&m,beat,pose,width,clamp(time*2,0,1));
    }else if(path.length>.0001f&&path.progress>0&&path.progress<1){
        float stride=planSteps(&path,fps);
        path.amplitude=clamp(stride/.63f,0,1);
        float s=path.progress*path.intervals;
        float ramp=smooth(s/.63f)*smooth((path.intervals-s)/.63f);
        float active=ramp*path.amplitude;
        path.run=m.run=ramp*smooth(stride/.50f)*pace(&path,frame,fps);
        for(int j=0;j<2;j++)step(&path,pose,j,width,height,m.leg+j);
        footPressure(&m,width,ramp);
        float stance=cosine(PI*s),push=sine(PI*s);
        m.effort=active;
        m.center.x+=active*(.009f+(.026f-.012f*m.run)*stance);
        m.center.z-=active*(.017f+.036f*push*push);
        m.center.z+=m.run*(.084f*push*push-.041f);
        m.swing=active*(1+.55f*m.run)*sine(PI*s-.20f);
        m.bank=-.018f*active*stance;
        rotation=-.105f*active*push;
        m.pelvicRoll=.034f*active*stance;
        m.roll=-.022f*active*stance;
        m.twist=(.084f+.052f*m.run)*active*sine(PI*s-.17f);
        m.lean+=.037f*active+.105f*m.run;
    }else if(o->walk&&!own&&o->count<2&&!seated){
        // A walk toggle with no route is a stationary rehearsal.
        float s=2*PI*frame/maxI(1,fps);
        for(int j=0;j<2;j++){
            float t=clamp((j?1.f:-1.f)*sine(s),0,1);
            m.leg[j].flight=t*t;
            m.leg[j].sole.z=.086f*t*t;
        }
        m.effort=1;m.swing=cosine(s);m.twist=.06f*m.swing;
        m.center.z-=.031f+.017f*cosine(2*s);m.center.x-=.028f*sine(s);
    }
    solveLegs(&m,width,rotation);
    return m;
}

// Numerical regressions measure in metres before projection. Quantized
// screen pixels cannot distinguish a sliding foot from a tracking camera.
static BOOL lengths(const BodyMotion *m){
    for(int j=0;j<2;j++){
        const LegPose *leg=m->leg+j;
        Vec a=sub(leg->hip,leg->knee),b=sub(leg->knee,leg->ankle);
        if(absF(dot(a,a)-.455f*.455f)>.00001f||absF(dot(b,b)-.455f*.455f)>.00001f)return FALSE;
        float edge=leg->pitch>0?-.069f:.201f;
        if(leg->sole.z+edge*sine(leg->pitch)<-.00001f)return FALSE;
    }
    return TRUE;
}
static Vec inWorld(Pose actor,Vec q){return add(actor.position,turn(q,actor.angle));}
// Recover the footprint from the actual pitched shoe. During roll the
// heel or toe remains fixed, while the sole's origin must move.
static Vec plantMark(Pose actor,const LegPose *l){
    float edge=l->pitch>0?-.069f:.201f;
    Vec pivot=vec(0,edge*cosine(l->pitch),edge*sine(l->pitch));
    Vec ground=inWorld(actor,add(l->sole,turn(pivot,l->yaw)));
    return sub(ground,turn(vec(0,edge,0),actor.angle+l->yaw));
}
static BOOL grounded(const Object *o,const Beat *beat,const Route *route,int frames){
    Vec last[2]={{0}};
    BOOL support[2]={FALSE,FALSE};
    int steps[2]={0};
    for(int i=0;i<=frames;i++){
        Pose p=beat?routePose(beat,route,i,NULL):atFrame(o,i);
        BodyMotion m=bodyMotion(o,p,beat,route,i,24,1,1,0,0);
        if(!lengths(&m))return FALSE;
        for(int j=0;j<2;j++){
            const LegPose *l=m.leg+j;
            Vec q=plantMark(p,l);
            if(l->flight==0){
                if(support[j]&&horizontal(last[j],q)>.00005f)return FALSE;
                if(absF(q.z)>.00001f)return FALSE;
                if(!support[j])steps[j]++;
                last[j]=q;
            }
            support[j]=l->flight==0;
        }
        if(!support[0]&&!support[1])return FALSE;
    }
    return steps[0]>=2&&steps[1]>=2&&support[0]&&support[1];
}
static BOOL paceTests(void){
    int flights=0;
    float slide=0;
    for(int pass=0;pass<3;pass++){
        int fps=pass==0?24:pass==1?30:60;
        Object o={.size={1,1,1},.walk=1,.count=4};
        o.keys[0]=(Key){0,0,{{0,0,0},0,0}};
        o.keys[1]=(Key){fps,0,{{0,1.2f,0},0,0}};
        o.keys[2]=(Key){2*fps,0,{{0,4.2f,0},0,0}};
        o.keys[3]=(Key){3*fps,0,{{0,5.4f,0},0,0}};
        Path plan={&o};
        keyedPath(&plan,fps);
        planSteps(&plan,fps);
        // The first two steps cover the walk. The next three cover the
        // faster middle section. Footprint spacing must grow with speed.
        if(plan.intervals!=7)return FALSE;
        float slow=footprintDistance(&plan,1)*plan.length;
        float fast=(footprintDistance(&plan,4)-footprintDistance(&plan,3))*plan.length;
        if(slow>.67f||fast<.83f||fast>1.055f)return FALSE;
        Vec last[2]={0};
        int stance[2]={0},air=0,heel=0,push=0,flat=0;
        WCHAR diagnostic[136];
        for(int i=0;i<=3*fps;i++){
            Pose p=atFrame(&o,i);
            BodyMotion m=bodyMotion(&o,p,NULL,NULL,i,fps,1,1,0,0);
            if(!lengths(&m)||(i<fps*3/4&&m.run)||(i==fps*3/2&&m.run<.98f)){
                wsprintfW(diagnostic,L"Gait error %d fps frame %d lengths %d pace %d permille\r\n",
                    fps,i,lengths(&m),(int)(1000*m.run));logLine(diagnostic);
                return FALSE;
            }
            int planted=0;
            for(int k=0;k<2;k++){
                LegPose foot=m.leg[k];
                Vec sole=plantMark(p,&foot);
                if(foot.flight&&foot.reaction)return FALSE;
                if(!foot.flight){
                    if(absF(sole.z)>.00001f)return FALSE;
                    if(foot.pitch>.06f&&foot.cushion[0]>0)heel++;
                    if(foot.pitch<-.15f&&foot.cushion[3]>0)push++;
                    if(!foot.pitch&&foot.reaction>.5f)flat++;
                    float slip=horizontal(last[k],sole);
                    if(stance[k]&&slip>slide)slide=slip;
                    planted++;
                }
                last[k]=sole;stance[k]=!foot.flight;
            }
            if(!planted){
                if(!m.run){logLine(L"Gait: walking lost support\r\n");return FALSE;}
                air++;
            }
        }
        if(!air||!stance[0]||!stance[1]||!heel||!push||!flat){
            logLine(L"Gait: missing heel, stance, toe-off or flight\r\n");return FALSE;
        }
        flights+=air;
    }
    WCHAR msg[144];
    wsprintfW(msg,L"Gait 24/30/60 fps: %d airborne samples, max planted slide %d um\r\n",flights,(int)(slide*1.e6f));
    logLine(msg);
    return slide<.00005f;
}
BOOL motionTestCases(void){
    if(!paceTests())return FALSE;
    static Object o;
    memset(&o,0,sizeof o);
    o.type=ACTOR;o.id=1;o.size=vec(1,1,1);
    Pose start={0},last={vec(0,3,0),0,0};
    Route route={0};
    Beat b={1,0,APPROACH,0,96,start,last};
    float peak=0,depth=0;
    for(int kind=LIFT_CUP;kind<=LIFT_CRATE;kind++){
        Beat take={1,0,kind,0,119};
        float force=0,squat=0;
        for(int i=0;i<=119;i++){
            BodyMotion m=bodyMotion(&o,start,&take,NULL,i,24,1,1,0,0);
            const LoadPose *p=&m.load;
            if(!lengths(&m)||m.leg[0].flight||m.leg[1].flight||
                absF(m.leg[0].sole.y+.045f)>.00001f||absF(m.leg[1].sole.y-.045f)>.00001f)return FALSE;
            float shoeY=.045f*(2*m.rightSupport-1);
            if(m.rightSupport<0||m.rightSupport>1||m.pressure.y-shoeY<-.069f||
               m.pressure.y-shoeY>.201f)return FALSE;
            if(p->prop.z<.8f||(p->lift>.0001f&&(p->grip<.999f||p->reach<.999f)))return FALSE;
            if((i==0||i==119)&&(p->grip||p->lift||p->force||p->squat))return FALSE;
            if(i==64&&absF(p->force-9.81f*p->mass)>.001f)return FALSE;
            if(force<p->force)force=p->force;
            if(squat<p->squat)squat=p->squat;
        }
        if(force<=peak||squat<=depth)return FALSE;
        peak=force;depth=squat;
    }
    if(!grounded(&o,&b,&route,96))return FALSE;
    route.count=1;route.via[0]=vec(0,1.5f,0);
    b.to.position=vec(1.5f,1.5f,0);b.to.angle=-90;
    if(!grounded(&o,&b,&route,96))return FALSE;
    b.action=FACE_ACTOR;b.to.position=start.position;b.to.angle=95;
    if(!grounded(&o,&b,&route,96))return FALSE;
    // Compare the heel anchors while lowering and while pushing up. The
    // seat height changes the knee angle but not the contact points.
    route=(Route){0};
    for(int j=0;j<2;j++){
        b.action=j?STAND_UP:SIT_DOWN;b.last=100;
        b.from=start;b.to=start;
        if(j)b.to.position.y=1;else b.from.position.y=-1;
        for(int i=j?0:60;i<=(j?45:100);i++){
            float seat=smooth(j?1-i/45.f:(i-60)/40.f);
            Pose p=routePose(&b,&route,i,NULL);
            BodyMotion m=bodyMotion(&o,p,&b,&route,i,24,1,1,seat,.465f);
            if(!lengths(&m))return FALSE;
            for(int k=0;k<2;k++){
                const LegPose *leg=m.leg+k;
                if(leg->flight||absF(leg->sole.y-(k?.345f:.255f))>.00001f)return FALSE;
            }
        }
    }
    o.walk=1;o.count=3;
    o.keys[0]=(Key){0,0,start};
    o.keys[1]=(Key){48,0,{vec(.36f,1.5f,0),-13,0}};
    o.keys[2]=(Key){96,0,last};
    if(!grounded(&o,NULL,NULL,96))return FALSE;
    o.keys[1].hold=1;
    BodyMotion hold=bodyMotion(&o,o.keys[1].pose,NULL,NULL,70,24,1,1,0,0);
    if(hold.effort||hold.leg[0].flight||hold.leg[1].flight)return FALSE;
    o.keys[1].hold=0;
    BodyMotion f=bodyMotion(&o,atFrame(&o,37),NULL,NULL,37,24,1,1,0,0);
    for(int i=1;i<3;i++)o.keys[i].frame=o.keys[i].frame*30/24;
    BodyMotion a=bodyMotion(&o,atFrame(&o,45),NULL,NULL,45,30,1,1,0,0);
    o.keys[1].frame=48;o.keys[2].frame=96;
    BodyMotion c=bodyMotion(&o,atFrame(&o,36),NULL,NULL,36,24,1,1,0,0);
    BodyMotion again=bodyMotion(&o,atFrame(&o,37),NULL,NULL,37,24,1,1,0,0);
    return horizontal(a.leg[0].ankle,c.leg[0].ankle)<.00001f&&
        absF(a.center.z-c.center.z)<.00001f&&digest(&f,sizeof f)==digest(&again,sizeof again);
}
