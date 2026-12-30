#include "active.h"
#include "forward.h"
#include "walk.h"
#include "life.h"
#include "cargo.h"
#include "team.h"
#include "solid.h"
#include "drama.h"
#include "skid.h"
#include "cloth.h"

// Recruitment is shared by the inspection bundles and the film envelope.
// A grasp recruits the forearm even before the load leaves its support.
float recruitment(const LoadPose *p,int region,float side){
    float hand=liftingHand(p,(int)side)?1.f:0.f;
    float drive;
    switch(region){
        case SOFT_UPPER:drive=hand*(.16f*p->reach+.28f*p->lift+.65f*p->effort);break;
        case SOFT_FOREARM:drive=hand*(.26f*p->grip+.75f*p->effort);break;
        case SOFT_THIGH:drive=.68f*p->squat+.58f*p->effort;break;
        case SOFT_CALF:drive=.36f*p->squat+.49f*p->effort+.09f*p->reach;break;
        case SOFT_TRAP:drive=.18f*p->reach*hand+.62f*p->effort;break;
        default:drive=.28f*p->reach*hand+.21f*p->squat+.56f*p->effort;
    }
    if(p->haul){
        if(region==SOFT_CALF||region==SOFT_THIGH)drive+=.22f*side*p->stance;
        else drive+=side*clamp(.004f*p->reaction.x,-.09f,.09f);
    }
    return clamp(drive,0,1);
}
// A contracting belly pulls material in from both ends. Its attachment
// points stay fixed. The derivative is positive even at full contraction.
float fibreStation(float drive,float t){
    return t+.54f*drive*t*(1-t)*(1-2*t);
}
ArmAngles swingAngles(const BodyMotion *motion,float side,float control,float gesture,float lagged,float seat,float lean){
    // Bring the hand to rest before the end of the beat, even on a cut.
    lagged=gesture+(lagged-gesture)*clamp(gesture*8,0,1);
    float arm=side*(control+motion->swing*.34f+.115f*(1-motion->effort))+gesture*1.22f;
    arm-=.42f*motion->lean;
    // Leave the free arm hanging closer to gravity as the trunk tips.
    if(motion->load.kind&&!liftingHand(&motion->load,(int)side))arm+=1.15f*motion->load.lean;
    float lap=seat*(1-gesture);
    arm+=(.113f+side*.057f-arm)*lap;
    float fore=arm+.28f+(side>0?.32f*(1-motion->effort):0)+
        .16f*motion->effort+.09f*side*motion->swing+.82f*motion->run+lagged*1.16f;
    fore+=(1.45f+lean-.012f*side-fore)*lap;
    int k=side>0;
    arm+=motion->restArm[k];
    fore+=motion->restArm[k]+motion->restElbow[k];
    return (ArmAngles){arm+motion->shoulderLift[k],fore+motion->shoulderLift[k]+motion->elbowFlex[k]};
}
void swingBones(ArmAngles a,float side,float width,float gesture,float lap,float flare,float time,Vec *upper,Vec *fore){
    // Abduct at the shoulder before waving so the palm clears the eyes.
    float apart=(.042f+.132f*gesture+.131f*flare)*width;
    float wave=gesture*(.055f+.045f*sine(10.f*time));
    *upper=mul(unit(vec(side*apart,.312f*sine(a.upper)-.036f,-.312f*cosine(a.upper))),.316f);
    *fore=mul(unit(vec(-side*(.016f+.104f*lap-.115f*flare)+wave,.268f*sine(a.fore),-.268f*cosine(a.fore))),.271f);
}
static Vec inStage(Vec v,float lean,float degrees){
    float scale=1/root(1+lean*lean);
    return turn(vec(v.x,(v.y+lean*v.z)*scale,(v.z-lean*v.y)*scale),degrees);
}
// Resolve the previous frame from the source timeline. The object passed
// to the renderer can contain synthetic route keys for just one beat.
static BodyMotion priorMotion(const Rig *r,const Object *o,int at,int fps,float width,float height,
        Pose *pose,float *seat,const Beat **action){
    const Project *p=r->timeline;
    const Route *route=r->route;
    const Beat *b=*action;
    float cushion=r->cushion;
    Object body;
    if(p){
        int i=findObject(p,o->id);
        if(i>=0){
            *pose=stagePose(p,p->obj+i,at,&body);
            o=&body;
            *seat=sittingAt(p,o->id,at,&cushion);
            b=speakingAt(p,at);
            route=b?p->routes+(b-p->drama.beats):NULL;
            if(b&&b->actor!=o->id&&!teamMember(b,route,o->id)&&
                !braceMember(b,o->id)&&!skidPeer(b,route,o->id))b=NULL;
        }
    }else if(b&&route&&b->actor==o->id&&b->last>b->first){
        *pose=routePose(b,route,at,NULL);
        if(b->action==SIT_DOWN||b->action==STAND_UP)*seat=seatWeight(b,at);
    }else if(o->count)*pose=atFrame(o,at);
    *action=b;
    return bodyMotion(o,*pose,b,route,at,fps,width,height,*seat,cushion);
}
static float excite(float value,float demand,float dt){
    float t=demand>value?.026f:.079f;
    return value+(clamp(demand,0,1)-value)*dt/(dt+t);
}
static void contract(MusclePair *pair,float front,float back,float dt){
    pair->front=excite(pair->front,front,dt);
    pair->back=excite(pair->back,back,dt);
}
static float magnitude(float v){return v<0?-v:v;}
// The contact solver samples an already driven actor. Apply its corrections
// after the same muscle solve on replay, before tracing skin or clothing.
void correctMotion(BodyMotion *m,const PoseCorrection *fix){
    m->lean-=fix->straighten;
    m->twist+=fix->yaw;
    if(fix->legs){
        m->center=add(m->center,fix->shift);
        for(int k=0;k<2;k++){
            LegPose *leg=m->leg+k;
            leg->hip=add(leg->hip,fix->shift);
            if(fix->legs&(1<<k))leg->knee=fix->knee[k];
        }
    }
}
// Replay a bounded history in the current stage frame. Evaluation order
// never changes excitation, relaxation or cloth inertia.
void poseFibres(FibreField *field,PoseTrace *trace,const Rig *r,const Object *o,Pose pose,BodyMotion *motion,
        int frame,int fps,float width,float height){
    memset(field,0,sizeof *field);
    int span=maxI(1,(fps+15)/30);
    float dt=(float)span/fps;
    if(trace)trace->dt=dt;
    int start=!r->timeline&&r->action?r->action->first:0;
    if(!r->action)for(int j=1;j<o->count&&o->keys[j].frame<=frame;j++)
        if(o->keys[j-1].hold||o->keys[j].frame==o->keys[j-1].frame)start=o->keys[j].frame;
    MusclePair tone[2][4]={0};
    ActiveState state={0};
    int actor=r->timeline?findObject(r->timeline,o->id):-1;
    Physique traits=actor>=0?r->timeline->profiles[actor].physique:(Physique){0};
    const LifeSample *life=actor>=0?lifeTrack(r->timeline,actor):NULL;
    float prevKnee[2]={0},prevArm[2]={0},prevZ=0;
    for(int i=POSE_SAMPLES-1;i>=0;i--){
        int at=maxI(start,frame-i*span);
        Pose a=pose;
        const Beat *b=r->action;
        float seat=r->seated;
        BodyMotion past;
        BodyMotion *m=motion;
        if(i){
            past=priorMotion(r,o,at,fps,width,height,&a,&seat,&b);
            m=&past;
        }
        BOOL initial=i==POSE_SAMPLES-1;
        float vertical=initial?0:clamp((m->center.z-prevZ)/dt,-1,1);
        prevZ=m->center.z;
        BOOL ordinary=!m->load.kind&&!m->driven&&!braceMember(b,o->id);
        if(ordinary&&life)lifeStance(m,life+limit(at,0,r->timeline->frames-1),width,seat);
        ArmAngles guide[2];
        float wave=reachAt(b,(float)at);
        for(int k=0;k<2;k++){
            const LegPose *l=m->leg+k;
            float side=k?1.f:-1.f,gesture=k?wave:0;
            ArmAngles angles=swingAngles(m,side,a.pose*DEG,gesture,k?reachAt(b,at-.072f*fps):0,seat,m->lean+seat*.09f);
            guide[k]=angles;
            float arm=clamp(angles.upper,-1,1);
            Vec thigh=unit(sub(l->knee,l->hip)),shin=unit(sub(l->ankle,l->knee));
            float knee=clamp(.54f*root(clamp(2-2*dot(thigh,shin),0,4))-.12f,0,1);
            float leg=clamp(knee+.26f*l->flight,0,1);
            float flex=initial?0:clamp((knee-prevKnee[k])/(5*dt),-1,1);
            float swing=initial?0:clamp((arm-prevArm[k])/(6*dt),-1,1);
            prevKnee[k]=knee;prevArm[k]=arm;
            float support=(m->walking?clamp(l->reaction,0,1.44f):
                l->reaction>0?2*l->reaction:1-clamp(l->flight*3,0,1))*(1-seat*seat);
            float plant=support*(.06f+.28f*m->effort+.23f*m->run+.28f*m->leg[!k].flight);
            float braking=support*clamp(.8f*knee+.63f*magnitude(vertical)-.31f*flex,0,1);
            float elbow=clamp((angles.fore-angles.upper-.28f)*.70f,0,1);
            MusclePair *pair=tone[k];
            contract(pair+SOFT_UPPER,.045f+.36f*elbow+.23f*arm+.34f*swing,
                .047f+.09f*elbow-.27f*arm-.33f*swing,dt);
            contract(pair+SOFT_FOREARM,.032f+.30f*elbow+.16f*gesture+.13f*magnitude(swing),
                .027f+.12f*elbow+.15f*gesture-.09f*swing,dt);
            contract(pair+SOFT_THIGH,plant+.84f*braking+.10f*l->flight,
                .23f*plant+.38f*leg+.31f*flex+.17f*braking,dt);
            contract(pair+SOFT_CALF,.042f+.32f*l->flight+.16f*braking,
                .81f*plant+.37f*braking+(.26f*clamp(vertical,0,1)+.44f*l->stancePhase*l->stancePhase)*support,dt);
        }
        if(ordinary){
            drivePose(&state,m,field,tone,guide,wave,seat,height,width,traits,dt);
        }else{
            memset(&state,0,sizeof state);
            memset(field->bank,0,sizeof field->bank);
        }
        if(!i)correctMotion(m,&r->correction);
        PoseSample *q=trace?trace->sample+i:NULL;
        Vec delta=turn(sub(a.position,pose.position),-pose.angle);
        float yaw=a.angle-pose.angle;
        if(q){
            q->lean=m->lean+seat*.09f;
            q->twist=m->twist;
            q->chest=add(delta,turn(add(m->center,vec(.40f*m->roll,.40f*q->lean,.40f)),yaw));
        }
        for(int k=0;k<2;k++){
            const LegPose *l=m->leg+k;
            float side=k?1.f:-1.f,gesture=k?reachAt(b,(float)at):0;
            ArmAngles angles=guide[k];
            if(ordinary){
                // Only drivePose modifies these angles after swingAngles.
                angles.upper+=m->shoulderLift[k];
                angles.fore+=m->shoulderLift[k]+m->elbowFlex[k];
            }
            float arm=clamp(angles.upper,-1,1);
            Vec thigh=unit(sub(l->knee,l->hip)),shin=unit(sub(l->ankle,l->knee));
            float knee=clamp(.54f*root(clamp(2-2*dot(thigh,shin),0,4))-.12f,0,1);
            float twist=clamp(m->twist-m->pelvis,-.4f,.4f);
            float leg=clamp(knee+.26f*l->flight,0,1);
            MusclePair *pair=tone[k];
            MusclePair effective[4];
            for(int j=0;j<4;j++)effective[j]=m->driven?m->limb[k][j]:pair[j];
            if(ordinary){
                MuscleBank *bank=field->bank+k;
                const TensilePath *p=bank->path;
                // Contractile shape lags neural recruitment. Feed the
                // same belly state to fascia and the garment constraints.
                effective[SOFT_UPPER].front=.38f*pair[0].front+.38f*p[LONG_BICEPS].belly+.24f*p[BRACHIALIS].belly;
                effective[SOFT_UPPER].back=.34f*pair[0].back+.66f*p[LONG_TRICEPS].belly;
                effective[SOFT_THIGH].front=.34f*pair[2].front+.26f*p[RECTUS_FEMORIS].belly+.40f*p[VASTI].belly;
                effective[SOFT_THIGH].back=.34f*pair[2].back+.66f*p[HAMSTRINGS].belly;
                effective[SOFT_CALF].back=.25f*pair[3].back+.43f*p[GASTROCNEMIUS].belly+.32f*p[SOLEUS].belly;
                effective[SOFT_CALF].front=.36f*pair[3].front+.64f*p[TIBIALIS].belly;
            }
            if(q){
                Vec upper,fore;
                swingBones(angles,side,width,gesture,seat*(1-gesture),m->abduction[k],(float)at/fps,&upper,&fore);
                float heading=yaw+m->twist/DEG;
                q->shoulder[k]=add(q->chest,turn(vec(.174f*side*width,0,0),heading));
                q->elbow[k]=add(q->shoulder[k],inStage(upper,q->lean,heading));
                q->wrist[k]=add(q->elbow[k],inStage(fore,q->lean,heading));
                q->elbowBend[k]=clamp((angles.fore-angles.upper)*.68f,0,1);
                q->bend[k]=knee;
                q->hip[k]=add(delta,turn(l->hip,yaw));
                q->knee[k]=add(delta,turn(l->knee,yaw));
                q->ankle[k]=add(delta,turn(l->ankle,yaw));
                for(int j=0;j<4;j++)q->tone[k][j]=effective[j];
            }
            if(!i&&ordinary){
                motion->recruited=1;
                for(int j=0;j<4;j++)motion->limb[k][j]=pair[j];
                motion->leg[k].thighDrive=clamp(pair[2].front+.45f*pair[2].back,0,1);
                motion->leg[k].calfDrive=clamp(pair[3].back+.38f*pair[3].front,0,1);
            }
            FibreLayer target[FIBRE_REGIONS];
            for(int j=0;j<FIBRE_REGIONS;j++){
                float load=m->load.kind?recruitment(&m->load,j,side):0;
                float signal=j<SOFT_THIGH?arm:j<=SOFT_CALF?leg:clamp(m->lean+side*twist+.22f*arm,-1,1);
                float level=clamp(load+.74f*magnitude(signal),0,1);
                float pitch=j==SOFT_CALF?-signal:signal;
                if(ordinary&&j<=SOFT_CALF){
                    level=clamp(effective[j].front+effective[j].back,0,1);
                    pitch=.38f*pitch+.62f*(effective[j].front-effective[j].back);
                }
                target[j]=(FibreLayer){vec(side*.0021f*level,.0045f*(pitch+.31f*load),.014f*level),
                    .136f*(side*level+twist)};
            }
            for(int tick=0;tick<4;tick++)advanceBands(field->side[k],target,.25f*dt);
        }
    }
    if(r->action&&r->action->action==STEADY_SELF&&r->action->actor==o->id)
        *field=balanceAt(r->action,r->route,frame,fps,width,height)->field;
    if(r->action&&r->action->action==WALK_TO&&r->action->actor==o->id)
        *field=walkAt(&r->route->walk,frame-r->action->first)->body.field;
}
static float distance(Vec a,Vec b){
    Vec d=sub(a,b);return root(dot(d,d));
}
// Volume of a series of elliptical frusta, omitting the shared factor
// pi * width * depth / 3. First compensate local centreline strain, then
// close the residual volume error over the complete curved muscle.
static float volume(const Vec *path,const float *radius,int count){
    float total=0;
    for(int i=1;i<count;i++){
        float a=radius[i-1],b=radius[i];
        total+=distance(path[i-1],path[i])*(a*a+a*b+b*b);
    }
    return total;
}
void balanceVolume(const Vec *rest,const Vec *posed,const float *profile,float *radius,int count){
    for(int i=0;i<count;i++){
        int a=maxI(0,i-1),b=minI(count-1,i+1);
        float before=distance(rest[a],rest[b]),after=distance(posed[a],posed[b]);
        radius[i]=profile[i]*root(clamp(before/clamp(after,.001f,10000),.48f,1.95f));
    }
    float actual=volume(posed,radius,count);
    if(actual>.00001f){
        float adjust=root(volume(rest,profile,count)/actual);
        for(int i=0;i<count;i++)radius[i]*=adjust;
    }
}

// A small cylindrical cloth patch follows each panel in its moving frame.
// Warp, weft and bias distances couple neighbours. A second-neighbour bend
// constraint limits creases. Rest lengths are never inferred from a fold.
typedef struct {
    Vec pos,prior;
    float fascia,fat,skin,bulge;
    float pressure,traction,twist,drag,grip;
} Node;
typedef struct {
    Node nodes[PANEL_Y][PANEL_X];
    Vec radial[PANEL_X];
    float pitch,radius,ease;
} Patch;
static void constrain(Node *a,Node *b,float rest,float stiffness){
    Vec delta=sub(a->pos,b->pos);
    float length=root(dot(delta,delta));
    if(length<.00001f)return;
    Vec d=mul(delta,.5f*stiffness*(1-rest/length));
    a->pos=sub(a->pos,d);b->pos=add(b->pos,d);
}
static float panelDepth(int material,float pressure){
    // The coarse cylinder retains a safety margin for interpolation.
    return clamp(clothDepth(material,.24f*pressure),.0012f,.0022f);
}
// Axial and circumferential slip share one friction budget. The skin
// follows a fraction of both, with the rest corrected on the panel.
static void panelContact(Node *v,Vec radial,float radius,float height,int material){
    float g=dot(v->pos,radial)-radius-v->bulge;
    float load=clamp(panelDepth(material,v->pressure)-g,0,.003f);
    if(load<=0)return;
    Vec tangent=vec(-radial.y,radial.x,0);
    float slip=v->pos.z-height-v->skin;
    float turn=dot(v->pos,tangent)-v->twist;
    float budget=.46f*load*v->grip;
    float length2=slip*slip+turn*turn;
    float scale=length2>budget*budget?budget/root(length2):1;
    float traction=scale*slip,drag=scale*turn;
    v->pressure+=load;
    v->traction+=traction;
    v->drag+=drag;
    v->bulge-=.24f*load;
    float old=v->skin,angle=v->twist;
    v->skin=clamp(old+.28f*traction,-.015f,.015f);
    v->twist=clamp(angle+.28f*drag,-.0016f,.0016f);
    v->pos.z+=v->skin-old-traction;
    v->pos=add(v->pos,mul(tangent,v->twist-angle-drag));
}
static void relax(Patch *panel,int region){
    int material=region==SOFT_COAT?LINED_COAT:region==SOFT_UPPER?SHIRT_SLEEVE:PANT_LEG;
    float pitch=panel->pitch;
    float across=2*sine(PI/PANEL_X)*(panel->radius+panel->ease);
    float bias=root(across*across+pitch*pitch);
    for(int k=0;k<3;k++){
        for(int j=0;j<PANEL_Y;j++)for(int i=0;i<PANEL_X;i++){
            int next=(i+1)%PANEL_X;
            Node *v=&panel->nodes[j][i];
            constrain(v,&panel->nodes[j][next],across,.58f);
            if(j){
                constrain(v,&panel->nodes[j-1][i],pitch,.75f);
                constrain(v,&panel->nodes[j-1][next],bias,.20f);
                constrain(&panel->nodes[j][next],&panel->nodes[j-1][i],bias,.20f);
            }
            if(j>1)constrain(v,&panel->nodes[j-2][i],2*pitch,.12f);
        }
        // Project onto the local skin tangent plane. The cuff, ankle and
        // top seam are stitched. The coat hem can swing free of the body.
        for(int j=0;j<PANEL_Y;j++)for(int i=0;i<PANEL_X;i++){
            Node *v=&panel->nodes[j][i];
            Vec r=panel->radial[i];
            if(j&&(j<PANEL_Y-1||region==SOFT_COAT))panelContact(v,r,panel->radius,pitch*j,material);
            float support=panel->radius+v->bulge;
            float axial=pitch*j+v->skin;
            float delta=dot(v->pos,r)-support;
            v->pos=add(v->pos,mul(r,clamp(delta,panelDepth(material,v->pressure),.016f)-delta));
            v->pos.z=clamp(v->pos.z,axial-.012f,axial+.014f);
            if(!j||(j==PANEL_Y-1&&region!=SOFT_COAT))
                v->pos=add(mul(r,support+panel->ease),vec(0,0,axial));
        }
    }
}
static float mound(float x,float width){
    float u=x/width,v=clamp(1-u*u,0,1);
    return v*v;
}
// Approximate the moving support for the inertial term. The final mesh
// is always placed on the actual joint frames by the garment renderer.
static Vec anchor(const LoadPose *p,int region,float side,float t){
    float hip=.183f*p->squat;
    if(region==SOFT_THIGH)
        return vec(0,.138f*p->squat*mound(t-.5f,.55f),hip*(1-t));
    Vec root=vec(0,.39f*p->lean,hip);
    if(region==SOFT_COAT)return vec(0,root.y*(1-t),hip);
    if(!liftingHand(p,(int)side))return root;
    Vec wrist=vec(p->prop.x-side*.18f,p->prop.y,.80f-p->prop.z);
    return mixV(root,wrist,t*p->reach);
}
// Local +Z descends along the garment. Keep the acceleration and
// gravity in that frame, including when a seated thigh is horizontal.
typedef struct {
    Vec start,hinge,end;
    float bend,tilt[2],drive[2],bias[2],chest[2];
} PanelState;
static PanelState loadPanel(const LoadPose *p,int region,float side){
    float elbow=liftingHand(p,(int)side)?(.27f*p->reach+.73f*p->lift):0;
    PanelState q={0};
    q.start=anchor(p,region,side,0);
    q.hinge=anchor(p,region,side,region==SOFT_UPPER?.54f:.5f);
    q.end=anchor(p,region,side,1);
    q.bend=region==SOFT_UPPER?elbow:region==SOFT_THIGH?-p->squat:p->lean;
    for(int i=0;i<2;i++){
        q.tilt[i]=region==SOFT_COAT?p->lean:region==SOFT_UPPER?
            (.28f*p->reach+.67f*elbow)*i:p->squat*(.80f-1.60f*i);
        q.drive[i]=recruitment(p,region+i,side);
        q.bias[i]=region==SOFT_THIGH&&i?-1.f:1.f;
        q.chest[i]=recruitment(p,SOFT_COAT,i?1.f:-1.f);
    }
    return q;
}
static PanelState posePanel(const PoseSample *a,int region,int k){
    PanelState q={0};
    if(region==SOFT_COAT){
        q.start=a->chest;
        q.end=mixV(a->hip[0],a->hip[1],.5f);
        q.hinge=mixV(q.start,q.end,.5f);
        q.bend=a->lean;
        for(int j=0;j<2;j++){
            q.chest[j]=clamp(.48f*a->tone[j][0].front+.23f*a->tone[j][0].back+
                magnitude(a->lean)+.57f*magnitude(a->twist),0,1);
            q.drive[0]+=.5f*q.chest[j];
        }
    }else{
        if(region==SOFT_THIGH){
            q.start=a->hip[k];q.hinge=a->knee[k];q.end=a->ankle[k];
            q.bend=-a->bend[k];
        }else{
            q.start=a->shoulder[k];q.hinge=a->elbow[k];q.end=a->wrist[k];
            q.bend=a->elbowBend[k];
        }
        for(int j=0;j<2;j++){
            MusclePair pair=a->tone[k][region+j];
            float sum=pair.front+pair.back;
            q.drive[j]=clamp(sum,0,1);
            q.bias[j]=(pair.front-pair.back)/(sum+.001f);
        }
    }
    q.start.z=-q.start.z;q.hinge.z=-q.hinge.z;q.end.z=-q.end.z;
    Vec top=unit(sub(q.hinge,q.start)),bottom=unit(sub(q.end,q.hinge));
    q.tilt[0]=top.y;q.tilt[1]=bottom.y;
    return q;
}
static PanelState tracePanel(const PoseTrace *trace,int region,int k,int tick){
    float sample=clamp(tick/(60*trace->dt),0,POSE_SAMPLES-1);
    int j=minI((int)sample,POSE_SAMPLES-2);
    float u=sample-j;
    PanelState a=posePanel(&trace->sample[j],region,k),b=posePanel(&trace->sample[j+1],region,k);
    a.start=mixV(a.start,b.start,u);a.hinge=mixV(a.hinge,b.hinge,u);a.end=mixV(a.end,b.end,u);
    a.bend+=u*(b.bend-a.bend);
    for(int i=0;i<2;i++){
        a.tilt[i]+=u*(b.tilt[i]-a.tilt[i]);
        a.drive[i]+=u*(b.drive[i]-a.drive[i]);
        a.bias[i]+=u*(b.bias[i]-a.bias[i]);
        a.chest[i]+=u*(b.chest[i]-a.chest[i]);
    }
    return a;
}
static Vec supportAt(const PanelState *q,int lower,float u){
    return lower?mixV(q->hinge,q->end,u):mixV(q->start,q->hinge,u);
}
static void advance(Patch *panel,int region,const PanelState *p,const PanelState *last,
                    const PanelState *prior,int first){
    float joint=region==SOFT_UPPER?.54f:.5f,bend=p->bend;
    const float g=9.81f/(60*60);
    for(int j=0;j<PANEL_Y;j++){
        float t=(float)j/(PANEL_Y-1);
        float u=t<joint?t/joint:(t-joint)/(1-joint);
        int lower=t>=joint;
        float drive=p->drive[lower];
        float tilt=p->tilt[0]+t*(p->tilt[1]-p->tilt[0]);
        Vec fall=mul(unit(vec(0,-tilt,1)),g);
        Vec motion=sub(add(supportAt(p,lower,u),supportAt(prior,lower,u)),mul(supportAt(last,lower,u),2));
        Vec accel=sub(fall,mul(motion,clamp(.005f/clamp(root(dot(motion,motion)),.0001f,10),0,1)));
        for(int i=0;i<PANEL_X;i++){
            Vec r=panel->radial[i];
            Node *v=&panel->nodes[j][i];
            v->pressure=v->traction=v->drag=0;
            float old=v->skin;
            v->twist*=.80f;
            float centre=mound(t-joint,.29f);
            float shear=.012f*bend*centre*r.y;
            float pull,bulge;
            if(region==SOFT_COAT){
                float chest=p->chest[r.x>=0];
                float chestWall=mound(t-.29f,.24f);
                pull=-.013f*chest*chestWall+.010f*bend*r.y*t;
                bulge=.006f*chest*chestWall+.0035f*p->drive[0]*mound(t-.70f,.24f);
            }else{
                // The bone is rigid. Only the muscle fraction of each
                // cross section follows shortening of the centreline.
                float front=r.y*p->bias[lower];
                float active=drive*(.81f+.19f*front);
                float strain=.54f*active*(1-6*u*(1-u));
                pull=.104f*(fibreStation(active,u)-u);
                bulge=.53f*panel->radius*(1/root(1+strain)-1)*mound(u-.5f,.48f);
            }
            // Deep fascia tracks the shortening belly. Fat lags and
            // slides under acceleration. Dermis couples to both layers
            // and follows the crease around the joint.
            v->fascia+=.61f*(pull+.35f*shear-v->fascia);
            v->fat+=.21f*(v->fascia-.57f*motion.z-v->fat);
            v->skin+=.37f*(.74f*v->fat+.26f*v->fascia+.65f*shear-v->skin);
            v->skin=clamp(v->skin,-.015f,.015f);
            v->bulge+=.42f*(bulge+.21f*(v->fat-v->fascia)-v->bulge);
            float fold=centre*bend*r.y;
            Vec target=mul(r,panel->radius+v->bulge+panel->ease+.0023f*fold);
            target.z=j*panel->pitch+v->skin+fold*.009f;
            if(first)v->prior=v->pos=target;
            Vec delta=add(mul(sub(v->pos,v->prior),.78f),accel);
            v->prior=v->pos;
            v->pos=add(v->pos,add(delta,mul(sub(target,v->pos),.16f)));
            Vec step=sub(v->pos,v->prior);
            float axial=step.z-(v->skin-old),turn=step.y*r.x-step.x*r.y;
            v->grip=clothGrip(3600*(axial*axial+turn*turn));
        }
    }
    relax(panel,region);
}
static float loadFade(const LoadPose *p){
    return p?clamp(8*p->seconds*p->phase,0,1)*clamp(8*p->seconds*(1-p->phase),0,1):1;
}
typedef float PanelDrag[PANEL_Y][PANEL_X];
static void drape(Fabric *out,const LoadPose *p,const PoseTrace *trace,int region,float side,PanelDrag drag){
    out->squat=p?p->squat:trace->sample[0].bend[side>0];
    out->lean=p?p->lean:trace->sample[0].lean;
    memset(out->transport,0,sizeof out->transport);
    out->hip[0]=out->hip[1]=out->thigh[0]=out->thigh[1]=vec(0,0,0);
    Patch *panel=allocate(sizeof *panel);
    panel->pitch=(region==SOFT_UPPER?.587f:region==SOFT_THIGH?.91f:.55f)/(PANEL_Y-1);
    panel->radius=region==SOFT_UPPER?.049f:region==SOFT_THIGH?.061f:.13f;
    panel->ease=region==SOFT_UPPER?.005f:.006f;
    for(int i=0;i<PANEL_X;i++){
        float a=i*(2*PI/PANEL_X);
        panel->radial[i]=unit(vec(cosine(a),sine(a),0));
    }
    // Reconstruct a bounded 300 ms history at 60 Hz. No previous frame,
    // cached character, or render order is needed when seeking the film.
    PanelState prior={0},last={0};
    for(int k=18;k>=0;k--){
        PanelState state;
        if(trace)state=tracePanel(trace,region,side>0,k);
        else{
            float t=p->phase-k/(60*p->seconds);
            LoadPose q=!k?*p:sharedGrip(p)?teamLoad(p->haul,p->track,p->partner,t):
                p->haul?haulLoad(p->haul,p->track,t):sampleLoad(p->kind,t,p->seconds);
            state=loadPanel(&q,region,side);
        }
        if(k==18)last=prior=state;
        advance(panel,region,&state,&last,&prior,k==18);
        prior=last;last=state;
    }
    float fade=loadFade(p);
    for(int j=0;j<PANEL_Y;j++)for(int i=0;i<PANEL_X;i++){
        Node *v=&panel->nodes[j][i];
        Vec r=panel->radial[i];
        float gap=dot(v->pos,r)-panel->radius-v->bulge;
        float carry=v->pos.z-panel->pitch*j-v->skin;
        float skew=dot(v->pos,vec(-r.y,r.x,0));
        if(drag)drag[j][i]=v->drag*fade;
        out->grid[j][i]=(Swatch){v->bulge*fade,v->skin*fade,
            panel->ease+fade*(gap-panel->ease),carry*fade,clamp(skew,-.012f,.012f)*fade,
            v->pressure*fade,v->traction*fade};
    }
    release(panel);
}
// Unroll the pose-independent garment coordinates onto the same material
// grid used for falls. X and Y are transverse; positive Z descends along
// the panel. The anatomical rotations have already been factored out.
static Binding swatchBinding(int panel,float t,float c,float d){
    Axes basis={{1,0,0},{0,1,0},{0,0,-1}};
    if(panel==JACKET_PANEL)return bindSolid(vec(3.92f*c,1.94f*d,28.9f-10.9f*t),basis);
    if(panel>=LEG_PANEL){
        float side=panel==LEG_PANEL?-1.f:1.f;
        return bindSolid(vec(side*2.5f+1.44f*c,1.94f*d,18-17.94f*t),basis);
    }
    float side=panel==ARM_PANEL?-1.f:1.f;
    // Material +X runs outward on the right arm and inward on the
    // left. Its axial component in panel coordinates is side*dx.
    basis.right=vec(0,0,side);
    basis.up=vec(-side,0,0);
    return bindSolid(vec(side*(4+12.93f*t),.97f*d,27-1.93f*side*c),basis);
}
void solveFabric(Fabric *out,const LoadPose *p,int region,float side){
    drape(out,p,NULL,region,side,NULL);
}
static void couple(Fabric *out,const LoadPose *p,const PoseTrace *trace,const FibreField *field,float width,float height){
    static DropMap map;
    map.scene.width=width;map.scene.height=height;
    map.sample=&map.snapshot;
    map.snapshot.field=field?*field:(FibreField){0};
    static PanelDrag drag[GARMENT_PANELS];
    drape(out,p,trace,SOFT_COAT,1,drag[JACKET_PANEL]);
    for(int k=0;k<2;k++){
        float side=k?1.f:-1.f;
        drape(out+ARM_PANEL+k,p,trace,SOFT_UPPER,side,drag[ARM_PANEL+k]);
        drape(out+LEG_PANEL+k,p,trace,SOFT_THIGH,side,drag[LEG_PANEL+k]);
        JointDrive *elbow=&map.snapshot.joint[1][k],*knee=&map.snapshot.joint[0][k];
        if(trace){
            const MusclePair *pair=trace->sample[0].tone[k];
            elbow->shortening[0]=.14f*pair[SOFT_UPPER].front;
            elbow->shortening[1]=.14f*pair[SOFT_UPPER].back;
            knee->shortening[0]=.14f*pair[SOFT_THIGH].back;
            knee->shortening[1]=.14f*pair[SOFT_THIGH].front;
        }else{
            float arm=recruitment(p,SOFT_UPPER,side),leg=recruitment(p,SOFT_THIGH,side);
            elbow->shortening[0]=.14f*arm;
            elbow->shortening[1]=.042f*arm;
            knee->shortening[0]=.038f*leg;
            knee->shortening[1]=.14f*leg;
        }
    }
    BodySolid *solid=beginSolid(&map);
    float fade=loadFade(p);
    // Solve coarse garment impulses, then return the additional contact
    // generated by contraction. Do not count the first impulse twice.
    for(int pass=0;pass<2;pass++){
        for(int k=0;k<GARMENT_PANELS;k++)for(int j=1;j<PANEL_Y-1;j++)for(int i=0;i<PANEL_X;i++){
            float t=(float)j/(PANEL_Y-1);
            float a=2*PI*i/PANEL_X,c=cosine(a),d=sine(a);
            Binding b=swatchBinding(k,t,c,d);
            Swatch *q=&out[k].grid[j][i];
            float normal=q->pressure,shear=q->traction,turn=drag[k][j][i];
            if(pass){
                Vec move=mul(readSolid(solid,&b),.47f*fade);
                int material=k==JACKET_PANEL?LINED_COAT:k<LEG_PANEL?SHIRT_SLEEVE:PANT_LEG;
                float overlap=c*move.x+d*move.y+panelDepth(material,normal)-q->gap;
                normal=clamp(.59f*overlap,0,clamp(.009f-normal,0,.009f));
                if(normal<=0)continue;
                float twist=d*move.x-c*move.y;
                float span=root(twist*twist+move.z*move.z);
                float fraction=.46f*normal/clamp(span,normal,1);
                shear=-fraction*move.z;turn=fraction*twist;
                q->pressure+=normal;q->traction+=shear;
            }
            transmitSolid(solid,&b,mul(vec(-c*normal-d*turn,-d*normal+c*turn,shear),.29f));
        }
        commitTraction(solid);
        relaxSolid(solid,pass?3:4);
    }
    // Surface sampling density is independent of the number of pressure
    // particles. Interpolate the displacement vector before projecting it
    // onto the actual skin normal at each garment vertex.
    for(int i=0;i<SKIN_COLS;i++){
        float angle=2*PI*i/SKIN_COLS,c=cosine(angle),d=sine(angle);
        for(int k=0;k<GARMENT_PANELS;k++)for(int j=0;j<SKIN_ROWS;j++){
            float t=(float)j/(SKIN_ROWS-1);
            Binding b=swatchBinding(k,t,c,d);
            Vec move=readSolid(solid,&b);
            out[k].transport[j][i]=mul(move,.47f*fade);
        }
    }
}
void solveOutfit(Fabric *out,const LoadPose *p,const FibreField *field,float width,float height){
    couple(out,p,NULL,field,width,height);
}
static BOOL identical(const void *a,const void *b,int bytes){
    const unsigned char *x=a,*y=b;
    for(int i=0;i<bytes;i++)if(x[i]!=y[i])return FALSE;
    return TRUE;
}
void poseOutfit(Fabric *out,const PoseTrace *trace,const FibreField *field,float width,float height,float fold){
    // The helper, subject and collision probes request the same sleeves.
    // Cache by complete material inputs, never by actor or frame number.
    typedef struct {
        float width,height,fold;
        PoseTrace trace;
        FibreField field;
        Fabric suit[GARMENT_PANELS];
    } Fitting;
    static Fitting recent[8];
    static int next;
    for(int j=0;j<COUNT(recent);j++){
        const Fitting *f=recent+j;
        if(f->width==width&&f->height==height&&f->fold==fold&&
            identical(&f->trace,trace,sizeof *trace)&&identical(&f->field,field,sizeof *field)){
            memcpy(out,f->suit,sizeof f->suit);
            return;
        }
    }
    couple(out,NULL,trace,field,width,height);
    const PoseSample *q=trace->sample;
    float thigh=0;
    for(int k=0;k<2;k++){
        float raise=unit(sub(q->knee[k],q->hip[k])).y;
        if(raise>thigh)thigh=raise;
    }
    out->squat=clamp(fold+.83f*thigh*thigh,0,1);
    Fitting *f=recent+next;
    next=(next+1)%COUNT(recent);
    f->width=width;f->height=height;f->fold=fold;
    f->trace=*trace;f->field=*field;
    memcpy(f->suit,out,sizeof f->suit);
}
static Swatch blend(Swatch a,Swatch b,float u){
    return (Swatch){a.skin+u*(b.skin-a.skin),a.slide+u*(b.slide-a.slide),
        a.gap+u*(b.gap-a.gap),a.carry+u*(b.carry-a.carry),a.skew+u*(b.skew-a.skew),
        a.pressure+u*(b.pressure-a.pressure),a.traction+u*(b.traction-a.traction)};
}
Swatch clothAt(const Fabric *panel,float c,float d,float t){
    float x=c<0?-c:c,y=d<0?-d:d;
    float a=x>y?y/x:2-x/clamp(y,.0001f,1);
    if(c<0)a=4-a;
    if(d<0)a=8-a;
    float v=clamp(t,0,1)*(PANEL_Y-1);
    int i=(int)a%PANEL_X,k=(i+1)%PANEL_X,j=minI((int)v,PANEL_Y-2);
    const Swatch *row=panel->grid[j],*next=panel->grid[j+1];
    float f=a-(int)a;
    Swatch q=blend(blend(row[i],row[k],f),blend(next[i],next[k],f),v-j);
    // Invert the octant slope parameter for the finer circular grid.
    float slope=a-(int)a;
    if((int)a&1)slope=1-slope;
    float arc=slope*(.25f*PI+.273f*(1-slope))*(4/PI);
    float column=((int)a+(((int)a&1)?1-arc:arc))*SKIN_STEP;
    int lo=(int)column%SKIN_COLS,hi=(lo+1)%SKIN_COLS;
    float across=column-(int)column,down=v*SKIN_STEP;
    int at=minI((int)down,SKIN_ROWS-2);
    const Vec *u=panel->transport[at],*w=panel->transport[at+1];
    Vec move=mixV(mixV(u[lo],u[hi],across),mixV(w[lo],w[hi],across),down-at);
    float radial=c*move.x+d*move.y;
    q.skin+=radial;
    q.gap=clamp(q.gap-.53f*radial,.0012f,.016f);
    float slide=clamp(q.slide+move.z,-.015f,.015f);
    q.carry-=.42f*(slide-q.slide);
    q.slide=slide;
    q.skew=clamp(q.skew+.58f*(c*move.y-d*move.x),-.012f,.012f);
    return q;
}
Vec coatMotion(const Fabric *panel,float c,float d,float z,float width){
    if(!panel)return vec(0,0,0);
    Swatch q=clothAt(panel,c,d,(1.466f-z)/.55f);
    float radial=q.skin+q.gap-.006f;
    float scale=clamp((1.485f-z)*16,0,1);
    return mul(vec(width*(c*radial-d*q.skew),width*(d*radial+c*q.skew),
        -q.slide-q.carry),scale);
}
Vec clearThighs(const Fabric *panel,Vec p,float d,float width){
    if(!panel||p.z>=1.17f)return p;
    // The hem belongs to the pelvis. Remove the trunk pitch there and
    // let the front edge ride up as each thigh comes forward.
    float hem=clamp((1.16f-p.z)/.25f,0,1);
    hem*=hem;
    float angle=panel->lean*hem,scale=1/root(1+angle*angle);
    float h=p.z-.975f;
    p.z=.975f+(h+angle*p.y)*scale+.084f*panel->squat*hem*clamp(.30f+d,0,1);
    p.y=(p.y-h*angle)*scale;
    // Both legs are expressed in the coat's local frame. Keep the fold,
    // pocket and button anchors outside the same trouser capsules.
    for(int j=0;j<2;j++){
        Vec axis=panel->thigh[j];
        Vec delta=sub(p,panel->hip[j]);
        float t=clamp(dot(delta,axis),0,.455f);
        Vec normal=sub(delta,mul(axis,t));
        float length=root(dot(normal,normal));
        float margin=width*(.096f+.007f*panel->squat);
        if(length<margin)p=add(p,mul(unit(normal),margin-length));
    }
    return p;
}
static __declspec(noinline) BOOL walkingFibres(void){
    static const Object walker={
        .size={1,1,1},.walk=1,.count=2,
        .keys={{0,0,{{0,0,0},0,0}},{48,0,{{.36f,1.5f,0},-13,0}}}
    };
    static const Rig rig={0};
    FibreField field;
    U32 first=0;
    for(int i=0;i<3;i++){
        int frame=i==1?37:16;
        BodyMotion m=bodyMotion(&walker,atFrame(&walker,frame),NULL,NULL,frame,24,1,1,0,0);
        poseFibres(&field,NULL,&rig,&walker,atFrame(&walker,frame),&m,frame,24,1,1);
        for(int j=SOFT_UPPER;j<=SOFT_THIGH;j+=2){
            const FibreBand *a=&field.side[0][j],*b=&field.side[1][j];
            if(a->skin.pull.z+b->skin.pull.z<=0||
                (a->skin.pull.z==a->fascia.pull.z&&b->skin.pull.z==b->fascia.pull.z))return FALSE;
        }
        U32 stamp=digest(&field,sizeof field);
        if(i==0)first=stamp;
        if((i==1&&stamp==first)||(i==2&&stamp!=first))return FALSE;
    }
    return TRUE;
}
static __declspec(noinline) BOOL seatedFibres(void){
    static const Object actor={.id=1,.type=ACTOR,.size={1,1,1}};
    static const Route route={0};
    static const Beat rise={.first=0,.last=48,.action=STAND_UP,.actor=1,.to={{0,1,0},0,0}};
    Rig r={.action=&rise,.route=&route,.cushion=.465f};
    static Fabric suit[GARMENT_PANELS],freeLeg;
    float tone[4],response=0;
    int contacts=0;
    U32 first=0;
    for(int pass=0;pass<4;pass++){
        int frame=pass==1?0:pass==2?47:12;
        Pose pose=routePose(&rise,&route,frame,NULL);
        r.seated=seatWeight(&rise,frame);
        BodyMotion m=bodyMotion(&actor,pose,&rise,&route,frame,24,1,1,r.seated,r.cushion);
        static FibreField field;
        static PoseTrace trace;
        poseFibres(&field,&trace,&r,&actor,pose,&m,frame,24,1,1);
        poseOutfit(suit,&trace,&field,1,1,0);
        tone[pass]=m.limb[0][SOFT_THIGH].front;
        if(!m.recruited||m.driven)return FALSE;
        if(frame==12){
            if(trace.sample[0].hip[0].z-trace.sample[8].hip[0].z<.15f)return FALSE;
            U32 stamp=digest(&field,sizeof field)^digest(suit,sizeof suit);
            drape(&freeLeg,NULL,&trace,SOFT_THIGH,-1,NULL);
            for(int y=1;y<PANEL_Y-1;y++)for(int x=0;x<PANEL_X;x++){
                float t=(float)y/(PANEL_Y-1),angle=2*PI*x/PANEL_X;
                float c=cosine(angle),d=sine(angle);
                Swatch a=clothAt(&freeLeg,c,d,t),b=clothAt(suit+LEG_PANEL,c,d,t);
                float diff=magnitude(b.skin-a.skin)+magnitude(b.slide-a.slide);
                if(diff>response)response=diff;
            }
            if(pass==0)first=stamp;
            else if(stamp!=first||tone[pass]!=tone[0])return FALSE;
        }
        if(!pass)for(int k=0;k<GARMENT_PANELS;k++)for(int y=0;y<PANEL_Y;y++)for(int x=0;x<PANEL_X;x++){
            Swatch q=suit[k].grid[y][x];
            if(!(q.gap>=.00119f&&q.gap<=.0161f&&magnitude(q.slide)<=.015f&&
                q.pressure>=0&&magnitude(q.traction)<=.46f*q.pressure+.000001f))return FALSE;
            if(q.pressure>.000001f)contacts++;
        }
    }
    WCHAR msg[160];
    wsprintfW(msg,L"Seat transfer: quadriceps %d -> %d permille, %d loaded sites, leg response %d um, reverse seek identical\r\n",
        (int)(tone[1]*1000),(int)(tone[0]*1000),contacts,(int)(response*1.e6f));
    logLine(msg);
    return contacts>0&&response>.00001f&&tone[0]>tone[1]+.18f&&tone[0]>tone[2]&&tone[0]<=1;
}
static BOOL outfitTests(void){
    static Fabric suit[GARMENT_PANELS];
    U32 stamps[3]={0};
    int sites[3]={0};
    for(int sweep=0;sweep<2;sweep++)for(int j=0;j<3;j++){
        int i=sweep?2-j:j;
        LoadPose pose=sampleLoad(LIFT_CUP+i,.46f,5);
        solveOutfit(suit,&pose,NULL,.96f,1);
        U32 stamp=digest(suit,sizeof suit);
        if(sweep){
            if(stamp!=stamps[i])return FALSE;
            continue;
        }
        stamps[i]=stamp;
        for(int k=0;k<GARMENT_PANELS;k++)for(int y=0;y<PANEL_Y;y++)for(int x=0;x<PANEL_X;x++){
            Swatch q=suit[k].grid[y][x];
            if(!(q.gap>=.00119f&&q.gap<=.0161f&&q.slide>=-.015f&&q.slide<=.015f&&
                q.pressure>=0&&q.pressure<=.0091f&&q.traction*q.traction<=.212f*q.pressure*q.pressure+.000000001f))return FALSE;
            if(q.pressure>.000001f)sites[i]++;
        }
        if(!sites[i])return FALSE;
    }
    WCHAR msg[128];
    wsprintfW(msg,L"Five garment panels: cup/bottle/crate %d/%d/%d loaded sites, reverse order identical\r\n",
        sites[0],sites[1],sites[2]);
    logLine(msg);
    return stamps[0]!=stamps[1]&&stamps[1]!=stamps[2]&&stamps[0]!=stamps[2];
}
static BOOL transmissionTests(void){
    // Replay one unchanged garment cut and alter only the right calf's
    // muscle paths. Test the interpolated cloth at off-grid vertices.
    static PoseTrace trace;
    static FibreField field;
    static Fabric rest[GARMENT_PANELS],active[GARMENT_PANELS];
    trace.dt=1.f/24;
    for(int i=0;i<POSE_SAMPLES;i++){
        PoseSample *p=trace.sample+i;
        p->chest=vec(0,0,1.38f);
        for(int j=0;j<2;j++){
            float side=j?1.f:-1.f;
            p->hip[j]=vec(side*.083f,0,.99f);
            p->knee[j]=vec(side*.083f,.055f,.54f);
            p->ankle[j]=vec(side*.083f,0,.09f);
            p->shoulder[j]=vec(side*.18f,0,1.39f);
            p->elbow[j]=vec(side*.22f,0,1.08f);
            p->wrist[j]=vec(side*.22f,.08f,.82f);
        }
    }
    field=(FibreField){0};
    TensilePath *calf=field.bank[1].path+GASTROCNEMIUS;
    calf->length=.42f;
    poseOutfit(rest,&trace,&field,1,1,0);
    calf->belly=.9f;calf->force=740;
    poseOutfit(active,&trace,&field,1,1,0);
    float skin=0,cloth=0,other=0;
    for(int j=0;j<2;j++)for(int i=0;i<50;i++){
        float t=.51f+.0097f*i,c=.17f,d=-root(1-c*c);
        Swatch a=clothAt(rest+LEG_PANEL+j,c,d,t),b=clothAt(active+LEG_PANEL+j,c,d,t);
        float offset=magnitude(b.skin-a.skin),motion=magnitude((b.skin+b.gap)-(a.skin+a.gap));
        if(!j&&offset>other)other=offset;
        if(j&&offset>skin)skin=offset;
        if(j&&motion>cloth)cloth=motion;
        if(!(b.gap>=.00119f&&b.gap<=.0161f&&magnitude(b.slide)<=.0151f))return FALSE;
    }
    WCHAR msg[124];
    wsprintfW(msg,L"Active calf only: skin %d um, cloth %d um, opposite skin %d um\r\n",
        (int)(1.e6f*skin),(int)(1.e6f*cloth),(int)(1.e6f*other));
    logLine(msg);
    return skin>.0001f&&cloth>.00005f&&other<.1f*skin;
}
int softTests(void){
    if(!activeTests())return FALSE;
    if(!transmissionTests())return FALSE;
    if(!outfitTests())return FALSE;
    if(!walkingFibres()||!seatedFibres())return FALSE;
    static const float profile[]={.025f,.21f,.61f,.92f,1,.90f,.62f,.23f,.025f};
    Vec rest[COUNT(profile)],posed[COUNT(profile)];
    float radius[COUNT(profile)];
    for(int j=0;j<=10;j++){
        float tension=.1f*j;
        for(int i=0;i<COUNT(profile);i++){
            float t=.125f*i,u=fibreStation(tension,t);
            rest[i]=vec(0,20*t*(1-t),300*t);
            posed[i]=vec(0,20*u*(1-u),300*u*(1-.20f*tension));
            if(i&&posed[i].z<=posed[i-1].z)return FALSE;
        }
        balanceVolume(rest,posed,profile,radius,COUNT(profile));
        float ratio=volume(posed,radius,COUNT(profile))/volume(rest,profile,COUNT(profile));
        if(!(ratio>.99999f&&ratio<1.00001f)||(j==10&&radius[4]<1.20f))return FALSE;
    }
    Node sampleNode={.pos={.06f,.003f,.014f},.grip=1};
    panelContact(&sampleNode,vec(1,0,0),.05f,.01f,SHIRT_SLEEVE);
    if(sampleNode.skin||sampleNode.bulge||sampleNode.twist)return FALSE;
    sampleNode.pos.x=.049f;
    Node fast=sampleNode;
    fast.grip=clothGrip(.36f);
    panelContact(&sampleNode,vec(1,0,0),.05f,.01f,SHIRT_SLEEVE);
    panelContact(&fast,vec(1,0,0),.05f,.01f,SHIRT_SLEEVE);
    float force=root(sampleNode.drag*sampleNode.drag+sampleNode.traction*sampleNode.traction);
    if(!(sampleNode.skin>0&&sampleNode.bulge<0&&sampleNode.pos.z<.014f&&
         sampleNode.twist>fast.twist&&fast.twist>0&&sampleNode.pos.y<fast.pos.y&&
         force<=.46001f*sampleNode.pressure&&force>=.45999f*sampleNode.pressure))return FALSE;
    static Fabric panel;
    for(int region=SOFT_UPPER;region<=SOFT_COAT;region+=2){
        LoadPose held=sampleLoad(LIFT_CRATE,.399f,5);
        solveFabric(&panel,&held,region,1);
        U32 stamp=digest(&panel,sizeof panel);
        float slide=0,slip=0,skin=0;
        for(int k=LIFT_CUP;k<=LIFT_CRATE;k++)for(int f=0;f<=12;f++){
            LoadPose p=sampleLoad(k,f/12.f,5);
            solveFabric(&panel,&p,region,1);
            for(int j=0;j<PANEL_Y;j++)for(int i=0;i<PANEL_X;i++){
                Swatch q=panel.grid[j][i];
                if(!(q.gap>.00119f&&q.gap<.0161f&&q.slide>=-.015f&&q.slide<=.015f))return FALSE;
                if((!f||f==12)&&(q.skin||q.slide||q.carry||q.skew))return FALSE;
                if(!j&&(q.carry>.00001f||q.carry<-.00001f))return FALSE;
                slide+=q.slide*q.slide;slip+=q.carry*q.carry;
                skin+=q.skin*q.skin;
            }
        }
        if(!(slide>.0001f&&slip>.0001f&&skin>.0001f))return FALSE;
        solveFabric(&panel,&held,region,1);
        if(stamp!=digest(&panel,sizeof panel))return FALSE;
        held.seconds=3;
        solveFabric(&panel,&held,region,1);
        if(stamp==digest(&panel,sizeof panel))return FALSE;
    }
    return TRUE;
}
