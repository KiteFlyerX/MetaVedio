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
BOOL tendonTests(void){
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
