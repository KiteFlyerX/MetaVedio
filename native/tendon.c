#include "dynamics.h"

// Effective paired sagittal paths. Origin and guide are fixed to the
// proximal bone. Insertion turns with the distal bone around local X.
// Dimensions are rig calibration data in metres at reference stature.
typedef struct {float origin,guide,offset,insertion,slack;} Path;
static const Path paths[]={
    {.120f,.044f,.036f,.143f,.070f}, // shoulder
    {.222f,.034f,.022f,.058f,.100f}, // elbow
    {.156f,.014f,.012f,.044f,.074f}, // wrist
    {.151f,.055f,.046f,.116f,.085f}, // hip
    {.284f,.043f,.029f,.067f,.135f}  // knee
};
static float distance(Vec v){return root(dot(v,v));}
static float excursion(const Path *p,float h,float w,float sign,float sn,float cs,float *arm){
    Vec origin=vec(0,sign*p->offset*w,p->origin*h);
    Vec guide=vec(0,sign*p->guide*w,0);
    float y=sign*p->offset*w,z=-p->insertion*h;
    Vec insertion=vec(0,y*cs-z*sn,y*sn+z*cs);
    Vec line=sub(guide,insertion);
    float length=distance(line);
    *arm=cross(insertion,mul(line,1/clamp(length,.0001f,1))).x;
    return distance(sub(origin,guide))+length;
}
float tendonMoment(LinkSystem *s,int link,float angle,float speed,float capacity,float dt){
    const Path *p=paths+(link-SHOULDER_L)/2;
    Motor *m=s->muscle+link;
    if(link>=TIBIA_L){
        int foot=link-TIBIA_L;
        angle-=s->flexion[foot];speed-=s->rate[foot];
    }
    float h=s->stature,w=s->breadth,arm;
    float rest=excursion(p,h,w,1,0,1,&arm),slack=p->slack*h;
    float optimal=rest-slack,maximum=capacity*s->scale/arm;
    float sn=sine(angle),cs=cosine(angle),torque=0;
    for(int i=0;i<2;i++){
        struct Tendon *t=m->path+i;
        t->length=excursion(p,h,w,i?-1.f:1.f,sn,cs,&t->arm);
        float fibre=t->length-slack-t->stretch;
        float strain=(fibre-optimal)/optimal;
        float shortening=t->arm*speed/optimal;
        float activation=i?m->negative.x:m->positive.x;
        float active=activation*clamp(1-3.4f*strain*strain,.08f,1)*
            clamp(1-.14f*shortening,.18f,1.38f)*(1-m->fatigue);
        float passive=clamp(strain-.055f,0,.35f);
        // A tensile series spring reaches rated force at 4% stretch.
        // Implicit viscous relaxation keeps the onset continuous at 240 Hz.
        float stiffness=maximum/(.04f*slack);
        float target=maximum*(active+3.6f*passive*passive)/stiffness;
        t->stretch+=(target-t->stretch)*dt/(.021f+dt);
        t->tension=stiffness*t->stretch;
        torque+=t->arm*t->tension;
        // Fascia and the overlying fat continue moving after unloading.
        float thickening=clamp(.58f*t->tension/maximum-.86f*strain+.27f*activation,0,1);
        t->belly+=(thickening-t->belly)*dt/((thickening>t->belly?.032f:.094f)+dt);
    }
    return torque;
}
// Reduced wrapping model in metres and newtons for the reference rig.
// The length integral and moment arms use the same pulley law. A force
// is calculated once even if the path contributes to two joint moments.
typedef struct {
    int primary,secondary;
    float r1,r2,fibre,tendon,capacity;
} Pulley;
static const Pulley route[PATH_COUNT]={
    {ARM_BEND,ARM_RAISE,.035f,.019f,.205f,.128f,410},   // long head of biceps
    {ARM_BEND,ARM_RAISE,-.024f,-.022f,.207f,.122f,490}, // long head of triceps
    {ARM_BEND,-1,.027f,0,.137f,.063f,380},
    {KNEE_FLEX,HIP_FLEX,-.042f,.029f,.254f,.186f,680},
    {KNEE_FLEX,-1,-.039f,0,.237f,.111f,1090},
    {KNEE_FLEX,HIP_FLEX,.032f,-.048f,.261f,.175f,930},
    {ANKLE_FLEX,KNEE_FLEX,-.049f,.021f,.159f,.276f,870},
    {ANKLE_FLEX,-1,-.046f,0,.137f,.224f,920},
    {ANKLE_FLEX,-1,.031f,0,.176f,.193f,400},
    {HIP_FLEX,-1,-.053f,0,.205f,.086f,1050}
};
static float spanAt(const Pulley *p,const float *q,float h,float w,float arm[2]){
    float length=(p->fibre+p->tendon)*h;
    for(int j=0;j<2;j++){
        int axis=j?p->secondary:p->primary;
        if(axis<0){arm[j]=0;continue;}
        float angle=q[axis]-(axis==KNEE_FLEX?.24f:axis==ARM_BEND?.48f:0);
        float radius=w*(j?p->r2:p->r1);
        length-=radius*(.74f*angle+.26f*sine(angle));
        arm[j]=radius*(.74f+.26f*cosine(angle));
    }
    return length;
}
void pullTendons(MuscleBank *bank,const float *angle,const float *activation,float height,float width,float strength,float dt){
    if(dt<=0)return;
    memset(bank->moment,0,sizeof bank->moment);
    for(int i=0;i<PATH_COUNT;i++){
        TensilePath *path=bank->path+i;
        const Pulley *p=route+i;
        float arm[2],length=spanAt(p,angle,height,width,arm);
        float optimum=p->fibre*height,limit=p->capacity*width*width*strength;
        float speed=path->length?(length-path->length)/(dt*optimum):0;
        float elongation=p->tendon*height*(1+.04f*path->force/limit);
        float stretch=(length-elongation)/optimum-1;
        float excitation=clamp(activation[i],0,1);
        float active=excitation*clamp(1-3.6f*stretch*stretch,.065f,1)*clamp(1+.13f*speed,.2f,1.32f);
        float passive=clamp(stretch-.055f,0,.38f);
        float target=limit*(active+3.1f*passive*passive);
        path->length=length;
        path->force+=(target-path->force)*dt/(dt+(target>path->force?.024f:.051f));
        float belly=clamp(.64f*path->force/limit+.26f*excitation-.78f*stretch,0,1);
        path->belly+=(belly-path->belly)*dt/(dt+(belly>path->belly?.035f:.088f));
        bank->moment[p->primary]+=arm[0]*path->force;
        if(p->secondary>=0)bank->moment[p->secondary]+=arm[1]*path->force;
    }
}
BOOL crossingTests(void){
    float q[FLEX_AXES]={.18f,.48f,.28f,.24f,.04f};
    int paired=0;
    for(int i=0;i<PATH_COUNT;i++){
        const Pulley *p=route+i;
        if(p->secondary>=0)paired++;
        for(int k=0;k<2;k++){
            int joint=k?p->secondary:p->primary;
            if(joint<0)continue;
            float saved=q[joint],arm[2],tmp[2];
            spanAt(p,q,.93f,1.06f,arm);
            q[joint]=saved+.003f;
            float high=spanAt(p,q,.93f,1.06f,tmp);
            q[joint]=saved-.003f;
            float low=spanAt(p,q,.93f,1.06f,tmp);
            q[joint]=saved;
            float residual=arm[k]+(high-low)/.006f;
            if(!(residual*residual<1.e-8f))return FALSE;
        }
    }
    MuscleBank bank={0};
    float excitation[PATH_COUNT]={0};
    excitation[GASTROCNEMIUS]=.68f;
    for(int i=0;i<60;i++)pullTendons(&bank,q,excitation,1,1,1,1.f/240);
    if(!(bank.moment[ANKLE_FLEX]<-10&&bank.moment[KNEE_FLEX]>4))return FALSE;
    float longCalf=bank.path[GASTROCNEMIUS].length,soleus=bank.path[SOLEUS].length;
    q[KNEE_FLEX]+=1;
    pullTendons(&bank,q,excitation,1,1,1,1.f/240);
    if(bank.path[SOLEUS].length!=soleus||bank.path[GASTROCNEMIUS].length>=longCalf-.014f)return FALSE;
    WCHAR msg[128];
    wsprintfW(msg,L"Tendon paths: %d per side, %d cross two axes, virtual work PASS\r\n",PATH_COUNT,paired);
    logLine(msg);
    return paired==5;
}
BOOL tendonTests(void){
    if(!crossingTests())return FALSE;
    static LinkSystem s;
    setupLinks(&s,1,1);
    const float dt=1.f/240;
    for(int j=0;j<COUNT(paths);j++){
        // Virtual work: the lever is minus the derivative of path length.
        for(int a=-5;a<=5;a++)for(int i=-1;i<=1;i+=2){
            float angle=.11f*a,arm,ignored;
            float u=angle+.002f,v=angle-.002f;
            float high=excursion(paths+j,.91f,1.08f,(float)i,sine(u),cosine(u),&ignored);
            float low=excursion(paths+j,.91f,1.08f,(float)i,sine(v),cosine(v),&ignored);
            excursion(paths+j,.91f,1.08f,(float)i,sine(angle),cosine(angle),&arm);
            float error=arm+(high-low)/.004f;
            if(error*error>1.e-8f||arm*i<=0)return FALSE;
        }
    }
    Motor *m=s.muscle+TIBIA_L;
    m->positive.x=m->negative.x=.57f;
    if(tendonMoment(&s,TIBIA_L,0,0,28,dt)!=0)return FALSE;
    float onset=m->path[0].tension;
    for(int i=0;i<80;i++)tendonMoment(&s,TIBIA_L,0,0,28,dt);
    float peak=m->path[0].tension;
    if(!(peak>3*onset&&onset>0&&m->path[0].stretch>0))return FALSE;
    tendonMoment(&s,TIBIA_L,-.42f,-2.2f,28,dt);
    if(m->path[0].tension<=m->path[1].tension)return FALSE;
    m->negative.x=0;
    for(int i=0;i<60;i++)tendonMoment(&s,TIBIA_L,-.42f,0,28,dt);
    if(tendonMoment(&s,TIBIA_L,-.42f,0,28,dt)<=0)return FALSE;
    m->positive.x=m->negative.x=0;
    for(int i=0;i<80;i++)tendonMoment(&s,TIBIA_L,0,0,28,dt);
    return m->path[0].tension<.1f&&m->path[0].belly>.001f;
}
