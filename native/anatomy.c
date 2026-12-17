#include "anatomy.h"

const WCHAR *const partNames[PART_COUNT]={
    L"颅骨与下颌",L"脊柱",L"肋骨与胸骨",L"骨盆",L"上肢骨",L"下肢骨",
    L"颈部肌群",L"躯干肌群",L"上肢肌群",L"下肢肌群",
    L"脑",L"咽喉与食管",L"双肺",L"心脏",L"膈肌",L"肝与胆囊",L"胃",
    L"肠道",L"双肾与输尿管",L"胰与脾",L"膀胱",L"主要血管",L"眼球",L"牙弓与舌"
};
// Rest anchor and vertical framing diameter in metres for each study.
// The offsets for disassembly are applied to the entire local frame.
typedef struct {Vec centre;float span;Vec offset;} Part;
static const Part parts[PART_COUNT]={
    {{0,0,1.67f},.31f,{0,0,.12f}},{{0,-.05f,1.26f},.83f,{0,-.29f,0}},
    {{0,0,1.29f},.41f,{0,.26f,0}},{{0,0,.94f},.38f,{0,-.14f,-.07f}},
    {{0,0,1.03f},1.05f,{0,-.19f,.16f}},{{0,0,.49f},1.16f,{0,-.17f,0}},
    {{0,0,1.51f},.43f,{.37f,0,.06f}},{{0,0,1.21f},.74f,{.54f,.07f,.05f}},
    {{0,0,1.04f},1.06f,{-.65f,.06f,.1f}},{{0,0,.49f},1.14f,{.45f,.06f,0}},
    {{0,-.017f,1.71f},.25f,{-.29f,0,.28f}},{{0,0,1.36f},.54f,{-.53f,0,.13f}},
    {{0,0,1.29f},.36f,{.32f,.02f,.10f}},{{-.025f,.029f,1.26f},.22f,{-.31f,.08f,.11f}},
    {{0,0,1.17f},.34f,{.40f,.05f,-.04f}},{{.036f,0,1.12f},.34f,{.26f,.1f,-.24f}},
    {{-.048f,0,1.11f},.25f,{-.33f,.16f,.03f}},{{0,.018f,.996f},.35f,{-.35f,.08f,-.20f}},
    {{0,-.037f,1.02f},.39f,{.22f,-.27f,-.43f}},{{-.029f,-.011f,1.106f},.29f,{-.54f,0,-.13f}},
    {{0,.02f,.919f},.19f,{-.25f,.07f,-.42f}},{{0,0,1.27f},.98f,{0,-.46f,0}},
    {{0,.068f,1.67f},.124f,{.22f,.09f,.29f}},{{0,.044f,1.592f},.115f,{.24f,.02f,.145f}}
};
Anatomy anatomyAt(const Expression *e,int frame,int fps,int appearance){
    float t=(float)frame/maxI(1,fps);
    float phase=1.64f*t+appearance;
    float beat=1.22f*t+.12f*appearance;
    float u=beat-(int)beat;
    Anatomy a={0};
    a.inhale=e->inhalation;
    a.breath=clamp(.5f+.43f*sine(phase)+.39f*a.inhale,0,1);
    a.pulse=u<.31f?sine(PI*u/.31f):0;
    a.swallow=e->swallow;a.jaw=e->jaw;
    a.diaphragmDrop=15*a.breath;
    a.ribExpansion=4*a.breath;
    a.sternumLift=7*a.breath;
    a.larynxLift=11*a.swallow;
    a.clavicleLift=2.6f*(a.breath-.5f)+2.4f*a.inhale;
    // Small turns come from the neck. Larger turns recruit the girdle.
    a.shoulderTurn=.17f*e->yaw*clamp((e->yaw*e->yaw-.0025f)*24,0,1);
    a.cervicalTurn=e->yaw-a.shoulderTurn;
    a.gazeX=e->gazeX;a.gazeZ=e->gazeZ;
    return a;
}
BOOL organRig(Rig *part,const Rig *rig,const Anatomy *body,int id){
    if(!(body->visible&PART_BIT(id)))return FALSE;
    *part=*rig;
    part->origin=world(part,mul(parts[id].offset,body->explode));
    return TRUE;
}
static void eyeballs(Rig *r,const Anatomy *body){
    for(int k=-1;k<=1;k+=2){
        Vec centre=vec(.031f*k,.067f,1.67f);
        Vec direction=unit(vec(body->gazeX,10.9f,body->gazeZ));
        Vec axis=add(centre,mul(direction,.0109f));
        Vec n=mul(direction,.001f);
        oval(r,centre,vec(.0121f,.0121f,.0121f),0xeadace,SOLID,40,28);
        rod(r,axis,add(axis,n),.0058f,.0055f,0x603b28,SOLID,32);
        rod(r,add(axis,n),add(axis,mul(n,1.43f)),.0024f,.0023f,0x160f0c,SOLID,28);
        rod(r,centre,vec(.018f*k,.008f,1.667f),.0028f,.0021f,0xe9ba80,SOLID,14);
        for(int j=0;j<4;j++){
            Vec w=vec(cosine(j*PI*.5f),0,sine(j*PI*.5f));
            Vec attach=add(centre,mul(w,.0118f));
            rod(r,add(centre,vec(0,-.039f,0)),attach,.0016f,.0021f,0xa64038,SOLID,10);
        }
    }
}
void assemble(Rig *rig,const Anatomy *a){
    Rig part;
    if(a->visible&(BONES_MASK|MUSCLE_MASK))skeleton(rig,a);
    if(a->visible&(PART_BIT(GLOBES)-PART_BIT(BRAIN)))viscera(rig,a);
    if(organRig(&part,rig,a,GLOBES))eyeballs(&part,a);
    if(organRig(&part,rig,a,DENTAL))oralStudy(&part,a);
}
View studyCamera(const Inspection *v,float height,float width,int w,int h){
    BOOL single=v->selected>=0&&v->selected<PART_COUNT&&v->visible==PART_BIT(v->selected);
    Vec centre=vec(0,0,.90f);
    float diameter=2.04f;
    if(single){
        const Part *p=parts+v->selected;
        centre=add(p->centre,mul(p->offset,v->explode));diameter=p->span;
    }else if(!(v->visible&~ORGAN_MASK)){
        centre.z=1.30f;diameter=1.14f;
    }
    if(!single){diameter+=.68f*v->explode;centre.z+=.10f*v->explode;}
    centre=vec(centre.x*width,centre.y*width,centre.z*height);
    float range=diameter*2.07f*clamp((float)h/w,1,1.8f)*clamp(height,.94f,1.17f)/v->zoom;
    float pitch=v->pitch*DEG;
    Vec ray=turn(vec(0,cosine(pitch),sine(pitch)),v->yaw);
    // Keep the nearest geometry in front of the renderer's 75 mm near
    // plane. Switch to optical zoom for very small isolated parts.
    float minimum=.09f+diameter*.55f;
    float fov=28;
    if(range<minimum){fov*=range/minimum;range=minimum;}
    return (View){add(centre,mul(ray,range)),centre,fov,0};
}
