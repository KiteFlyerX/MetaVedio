#include "response.h"

static float magnitude(float x){return x<0?-x:x;}
static void relax(float *x,float target,float dt,float attack,float release){
    float tau=target>*x?attack:release;
    *x+=(target-*x)*dt/(tau+dt);
    if(*x<1.e-7f)*x=0;
}

// The superficial layer reacts quickly. A slower underlying layer and the
// opposing palm retain part of the indentation after release. Saturate
// against the underlying bone. No force can pull detached surfaces back.
float pressPad(PadState *p,float normal,float travel,float dt,float friction){
    float load=clamp(normal,0,320);
    relax(&p->skin,.0038f*load/(47+load),dt,.009f,.043f);
    relax(&p->deep,.0096f*load/(104+load),dt,.036f,.104f);
    relax(&p->palm,.0045f*load/(90+load),dt,.015f,.052f);
    if(load<=0||friction<=0){
        p->shear=0;p->sliding=FALSE;
        return 0;
    }
    // Elastic predictor followed by return to the Coulomb limit. On a
    // reversal unload the bristles before allowing reverse sliding.
    const float stiffness=8300;
    float trial=p->shear+travel;
    float limit=friction*load/stiffness;
    BOOL moving=p->sliding&&p->shear*travel>0;
    p->sliding=magnitude(trial)>limit*(moving?.79f:1);
    if(!p->sliding){p->shear=trial;return trial*stiffness;}
    p->shear=trial<0?-.79f*limit:.79f*limit;
    float slip=trial-p->shear;
    p->slip+=slip;
    p->distance+=magnitude(slip);
    p->work+=stiffness*p->shear*slip;
    return stiffness*p->shear;
}

// Impulse for an incidental, inelastic collision. Do not add energy for
// pre-existing penetration: only closing velocity can transfer momentum.
// Limit deceleration to what the soft patch can develop during this step.
float contactImpulse(float speed,float effectiveMass,float depth,float dt){
    float closing=clamp(speed,0,4);
    return clamp(effectiveMass*closing,0,dt*clamp(6800*depth+72*closing,0,320));
}
BOOL responseTests(void){
    PadState pad={0};
    float dt=1.f/240;
    float first=pressPad(&pad,130,.002f,dt,.55f);
    if(!(first>0&&first<71.5f&&!pad.sliding&&!pad.slip&&pad.skin>pad.deep))return FALSE;
    float second=pressPad(&pad,130,.015f,dt,.55f);
    if(!(second<71.5f&&pad.sliding&&pad.distance>0&&pad.work>0))return FALSE;
    float slip=pad.slip;
    if(pressPad(&pad,130,-.001f,dt,.55f)>=second||pad.slip!=slip||pad.sliding)return FALSE;
    if(pressPad(&pad,130,-.03f,dt,.55f)>=0||!(pad.slip<slip&&pad.distance>slip))return FALSE;
    for(int i=0;i<80;i++)pressPad(&pad,220,0,dt,.55f);
    float peak=pad.skin+pad.deep;
    if(!(peak>.008f&&peak<.012f&&pad.palm<.004f))return FALSE;
    if(pressPad(&pad,0,.01f,dt,.55f)||pad.shear||!(pad.skin+pad.deep<peak&&pad.deep>.004f))return FALSE;
    for(int i=0;i<360;i++)pressPad(&pad,0,0,dt,.55f);
    if(pad.skin||pad.deep||pad.palm)return FALSE;
    return !contactImpulse(-1,18,.02f,dt)&&!contactImpulse(0,18,.02f,dt)&&
        contactImpulse(.05f,2,.006f,dt)>.099f;
}
