#include "anatomy.h"

const WCHAR *const partNames[PART_COUNT]={
    L"颅骨与下颌",L"脊柱",L"肋骨与胸骨",L"骨盆",L"上肢骨",L"下肢骨",
    L"颈部肌群",L"躯干肌群",L"上肢肌群",L"下肢肌群",
    L"脑",L"咽喉与食管",L"双肺",L"心脏",L"膈肌",L"肝与胆囊",L"胃",
    L"肠道",L"双肾与输尿管",L"胰与脾",L"膀胱",L"主要血管",L"眼球",L"牙弓与舌",
    L"表情肌",L"颊脂垫",L"面部皮肤"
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
    {{0,.068f,1.67f},.124f,{.22f,.09f,.29f}},{{0,.044f,1.592f},.115f,{.24f,.02f,.145f}},
    {{0,.044f,1.637f},.227f,{-.26f,.05f,.02f}},{{0,.054f,1.628f},.174f,{.46f,.07f,.29f}},
    {{0,0,1.67f},.31f,{.53f,.03f,.01f}}
};
static Vec layerOffset(int id,BOOL faceOnly){
    if(!faceOnly)return parts[id].offset;
    float x=id==SKULL||id==DENTAL?3.f:id==FACE_MUSCLE||id==GLOBES?1.f:id==CHEEK_FAT?-1.f:-3.f;
    return vec(x*.100f,0,0);
}
Anatomy anatomyAt(const Expression *e,int frame,int fps,int appearance){
    float t=(float)frame/maxI(1,fps);
    // Bounded phase displacement, never t * current emotion. Seeking
    // backwards or entering a reaction late cannot reset the heart.
    float distress=clamp(.55f*e->inner-.42f*e->smile+.45f*e->avert,0,1);
    float alert=clamp(.61f*e->inhalation+.40f*distress+.28f*e->swallow+
        .26f*clamp(e->brow,0,1),0,1);
    float ease=clamp(e->smile,0,1)*(1-alert);
    float phase=1.64f*t+appearance+e->breathOffset+.17f*alert+.12f*ease;
    float beat=1.22f*t+.12f*appearance+e->pulseOffset+.061f*alert+.016f*sine(phase)-.018f*ease;
    float u=beat-(int)beat;
    if(u<0)u++;
    Anatomy a={0};
    a.inhale=e->inhalation;
    float rest=.5f+(.43f-.056f*distress+.055f*e->exertion)*sine(phase);
    a.breath=clamp(rest+(1-rest)*.68f*a.inhale-rest*(.16f*e->swallow+.09f*ease),0,1);
    float systole=u<.34f?sine(PI*u/.34f):0;
    a.pulse=clamp(systole*systole*(.83f+.17f*alert-.08f*ease),0,1);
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
    if(body->explode)part->origin=world(part,mul(layerOffset(id,body->faceOnly),body->explode));
    return TRUE;
}
static void eyeballs(Rig *r,const Anatomy *body){
    for(int k=-1;k<=1;k+=2){
        const Iris *iris=r->makeup?r->makeup->iris+(k>0):NULL;
        BOOL valid=iris&&iris->valid;
        Vec pivot=valid?iris->center:r->face->side[k>0].orbit;
        Vec centre=add(vec(0,0,1.553f),mul(pivot,.001f));
        Vec direction=valid?iris->axis:unit(vec(body->gazeX,10.9f,body->gazeZ));
        Vec axis=add(centre,mul(direction,.0109f));
        Vec n=mul(direction,.001f);
        oval(r,centre,vec(.0121f,.0121f,.0121f),0xeadace,SOLID,40,28);
        rod(r,axis,add(axis,n),.0058f,.0055f,0x603b28,SOLID,32);
        rod(r,add(axis,n),add(axis,mul(n,1.43f)),.0024f,.0023f,0x160f0c,SOLID,28);
        rod(r,centre,add(centre,vec(-.013f*k,-.052f,-.003f)),.0028f,.0021f,0xe9ba80,SOLID,14);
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
    for(int i=CHEEK_FAT;i<=FACE_SKIN;i++)if(organRig(&part,rig,a,i))studySurface(&part,a,i);
}
static float transition(float t){
    t=clamp(t,0,1);
    return t*t*(3-2*t);
}
static Axes hipFrame(Vec a,Vec b){
    Vec x=unit(sub(b,a)),y=unit(vec(-x.y,x.x,0));
    return (Axes){x,y,cross(x,y)};
}
// The chest is already rotated by the rigid rig. Express the pelvic
// frame inside it so that the lumbar end tracks both actual hip joints.
static Vec inChest(const Rig *r,Vec v,float yaw){
    v=turn(v,-yaw/DEG);
    if(r->lean)v=vec(v.x,(v.y-r->lean*v.z)*r->leanScale,(v.z+r->lean*v.y)*r->leanScale);
    if(r->nodCos)v=vec(v.x*r->tiltCos-v.z*r->tiltSin,v.y,v.z*r->tiltCos+v.x*r->tiltSin);
    return v;
}
void poseSpine(Spine *spine,const BodyMotion *m,const Rig *r,float yaw,float neck){
    Axes hips=hipFrame(m->leg[0].hip,m->leg[1].hip);
    Vec right=inChest(r,hips.right,yaw),up=inChest(r,hips.up,yaw);
    const Vec x={1,0,0},z={0,0,1};
    // Integrate segment tangents from L5 to the rib cage, then from T1
    // to the atlas. Distribute the residual over each chain so the arm
    // sockets and head pivot stay on the existing IK targets.
    enum { SHOULDER=14, CERVICAL=17, ATLAS=VERTEBRAE-1 };
    for(int i=0;i<VERTEBRAE;i++){
        Vertebra *v=spine->joint+i;
        float h=vertebraHeight(i);
        float t=transition((h-vertebraHeight(0))/(vertebraHeight(SHOULDER)-vertebraHeight(0)));
        float c=transition((h-vertebraHeight(CERVICAL))/(vertebraHeight(ATLAS)-vertebraHeight(CERVICAL)));
        Vec across=mixV(right,x,t),axis=mixV(up,z,t);
        // Apply the integrated lumbar departure from the hip/chest arc
        // inside the chain. Keep both hip and shoulder sockets fixed.
        if(t>0&&t<1){
            Vec bend=mul(m->lumbar,4*t*(1-t));
            across=add(across,cross(bend,across));
            axis=add(axis,cross(bend,axis));
        }
        if(c>0){
            float turnHead=clamp(neck,-.9f,.9f)*c;
            across=vec(cosine(turnHead),sine(turnHead),0);
            axis=mixV(z,inChest(r,z,0),c);
        }
        v->axes.up=unit(axis);
        v->axes.front=unit(cross(v->axes.up,across));
        v->axes.right=cross(v->axes.front,v->axes.up);
        if(!i)v->center=add(vec(0,0,.975f),mul(v->axes.up,h-.975f));
        else v->center=add(v[-1].center,mul(add(v[-1].axes.up,v->axes.up),.5f*(h-vertebraHeight(i-1))));
    }
    Vec error=sub(spine->joint[SHOULDER].center,vec(0,0,vertebraHeight(SHOULDER)));
    Vec top=sub(sub(spine->joint[ATLAS].center,vec(0,0,vertebraHeight(ATLAS))),error);
    for(int i=0;i<VERTEBRAE;i++){
        float t=transition((float)i/SHOULDER);
        float c=transition((float)(i-CERVICAL)/(ATLAS-CERVICAL));
        Vertebra *v=spine->joint+i;
        v->center=sub(v->center,add(mul(error,t),mul(top,c)));
    }
}
static Vec sectionPoint(const Vertebra *v,Vec p){
    return add(v->center,add(mul(v->axes.right,p.x),mul(v->axes.front,p.y)));
}
Vec spineSurface(const Spine *spine,Vec p,Vec *normal){
    if(p.z<=vertebraHeight(0)||p.z>=vertebraHeight(VERTEBRAE-1)){
        int i=p.z<=vertebraHeight(0)?0:VERTEBRAE-1;
        const Vertebra *v=spine->joint+i;
        *normal=rotateAxes(&v->axes,*normal);
        return add(sectionPoint(v,p),mul(v->axes.up,p.z-vertebraHeight(i)));
    }
    int i=p.z<1.129f?(int)((p.z-.974f)/.031f):p.z<1.441f?
        5+(int)((p.z-1.129f)/.026f):17+(int)((p.z-1.441f)/.021f);
    i=minI(i,VERTEBRAE-2);
    float h=vertebraHeight(i),inv=1/(vertebraHeight(i+1)-h);
    float t=clamp((p.z-h)*inv,0,1);
    const Vertebra *a=spine->joint+i,*b=a+1;
    Vec left=sectionPoint(a,p),right=sectionPoint(b,p);
    // Cofactor of the deformation gradient, including axial shear.
    Vec x=mixV(a->axes.right,b->axes.right,t),y=mixV(a->axes.front,b->axes.front,t);
    Vec z=mul(sub(right,left),inv),n=*normal;
    *normal=add(add(mul(cross(y,z),n.x),mul(cross(z,x),n.y)),mul(cross(x,y),n.z));
    return mixV(left,right,t);
}
BOOL spineTests(void){
    static Spine spine;
    BodyMotion m={0};
    Rig r={.scale={1,1,1},.cs=1};
    m.leg[0].hip=vec(-.084f,0,.975f);m.leg[1].hip=vec(.084f,0,.975f);
    poseSpine(&spine,&m,&r,0,0);
    for(int i=0;i<VERTEBRAE;i++){
        Vec p=vec(.10f,.06f,vertebraHeight(i)),n=vec(1,0,0);
        Vec d=sub(spineSurface(&spine,p,&n),p);
        if(!(dot(d,d)<1.e-10f&&n.x>.999f))return FALSE;
    }
    r.lean=.28f;r.leanScale=1/root(1+r.lean*r.lean);
    r.cs=cosine(.23f);r.sn=sine(.23f);
    r.pivot=vec(0,0,.975f);r.nodCos=1;r.tiltCos=cosine(.08f);r.tiltSin=sine(.08f);
    m.leg[0].hip=vec(-.084f,.011f,.979f);m.leg[1].hip=vec(.084f,-.011f,.971f);
    poseSpine(&spine,&m,&r,.23f,-.36f);
    Vec n={1,0,0},left=spineSurface(&spine,vec(-.084f,0,.974f),&n);
    Vec right=spineSurface(&spine,vec(.084f,0,.974f),&n);
    Vec pelvis=unit(sub(world(&r,right),world(&r,left)));
    if(dot(pelvis,unit(sub(m.leg[1].hip,m.leg[0].hip)))<.9999f)return FALSE;
    Vec socket=vec(.174f,0,1.394f),d=sub(spineSurface(&spine,socket,&n),socket);
    if(dot(d,d)>1.e-10f)return FALSE;
    float peak=0;
    for(int i=0;i<VERTEBRAE-1;i++){
        const Vertebra *v=spine.joint+i;
        Vec offset=sub(v->center,vec(0,0,vertebraHeight(i)));
        if(dot(offset,offset)>peak)peak=dot(offset,offset);
        if(dot(v->axes.up,v[1].axes.up)<.98f||dot(v->axes.right,v[1].axes.right)<.97f)return FALSE;
        for(int side=-1;side<=1;side+=2){
            Vec p=vec(.11f*side,.086f,vertebraHeight(i)+.008f),normal=vec(0,1,0);
            Vec a=spineSurface(&spine,p,&normal),b=spineSurface(&spine,add(p,vec(0,0,.005f)),&n);
            float error=dot(unit(normal),unit(sub(b,a)));
            if(!(error*error<.00001f))return FALSE;
        }
    }
    WCHAR msg[144];
    wsprintfW(msg,L"Spine: 24 levels, hip alignment, fixed sockets, normal check, peak bend %d um\r\n",(int)(root(peak)*1.e6f));
    logLine(msg);
    return peak>.000001f&&peak<.0016f;
}
static BOOL limb(int id){
    return id==ARM_BONES||id==ARM_MUSCLE||id==LEG_BONES||id==LEG_MUSCLE;
}
static Rig *carrier(StudyPose *follow,int id){
    return id==BRAIN||(PART_BIT(id)&FACE_MASK)?&follow->head:&follow->trunk;
}
// Keep exploded layers apart in the study frame. Applying the offset
// before rotation would swing the isolated heart around the pelvis.
Vec posedLayer(Rig *layer,StudyPose *follow,int id,float explode){
    if(!limb(id))*layer=*carrier(follow,id);
    if(!follow->trunk.drop&&!limb(id)&&id!=PELVIS&&carrier(follow,id)==&follow->trunk)
        layer->spine=&follow->spine;
    if(id==PELVIS&&!follow->trunk.drop){
        // Anchor the acetabula on the femoral heads. The pelvis twists
        // opposite the shoulders, even when the chest pitches forward.
        Vec a=follow->motion.leg[0].hip,b=follow->motion.leg[1].hip;
        follow->pelvis=hipFrame(a,b);
        layer->basis=&follow->pelvis;
        layer->cs=1;layer->sn=layer->lean=layer->nodCos=0;
        layer->origin=sub(mixV(a,b,.5f),mul(follow->pelvis.up,.916f*follow->height));
    }
    Vec offset=mul(parts[id].offset,explode);
    offset=vec(offset.x*layer->scale.x,offset.y*layer->scale.y,offset.z*layer->scale.z);
    layer->origin=add(layer->origin,offset);
    return offset;
}
View studyCamera(const Inspection *v,float height,float width,int w,int h,StudyPose *follow){
    BOOL single=v->selected>=0&&v->selected<PART_COUNT&&v->visible==PART_BIT(v->selected);
    BOOL faceOnly=(v->visible&~FACE_MASK)==0;
    Vec centre=vec(0,0,.90f);
    float diameter=2.04f;
    if(single){
        const Part *p=parts+v->selected;
        centre=add(p->centre,mul(layerOffset(v->selected,faceOnly),v->explode));diameter=p->span;
    }else if(faceOnly){
        centre.z=1.664f;
        float spread=.86f*h/w;
        diameter=.31f+v->explode*clamp(spread-.31f,.03f,.55f);
    }else if(!(v->visible&~ORGAN_MASK)){
        centre.z=1.30f;diameter=1.14f;
    }
    if(!single&&!faceOnly){diameter+=.68f*v->explode;centre.z+=.10f*v->explode;}
    if(follow&&single){
        int id=v->selected;
        Rig r={0};r.scale=vec(width,width,height);
        Vec offset=posedLayer(&r,follow,id,v->explode);
        if(limb(id)){
            BOOL leg=id==LEG_BONES||id==LEG_MUSCLE;
            Vec mid={0};
            for(int j=0;j<2;j++){
                if(leg){
                    LegPose *l=follow->motion.leg+j;
                    mid=add(mid,add(l->hip,l->sole));
                }else mid=add(mid,add(follow->arm[j].shoulder,follow->arm[j].wrist));
            }
            centre=add(offset,mul(mid,.25f));diameter=leg?1.36f:1.59f;
        }else centre=world(&r,parts[id].centre);
    }else if(follow&&!(v->visible&~ORGAN_MASK))centre=world(&follow->trunk,centre);
    else centre=vec(centre.x*width,centre.y*width,centre.z*height);
    float aspect=faceOnly&&!single?1:clamp((float)h/w,1,1.8f);
    float range=diameter*2.07f*aspect*clamp(height,.94f,1.17f)/v->zoom;
    if(follow&&!single&&!faceOnly&&follow->trunk.drop&&(v->visible&(BONES_MASK|MUSCLE_MASK))){
        const DropSample *drop=follow->trunk.drop->sample;
        centre=mixV(drop->pos[D_HEAD],mixV(drop->pos[D_ANKLE],drop->pos[D_ANKLE+1],.5f),.5f);
        range*=.74f;
    }else if(follow&&!single&&!faceOnly&&follow->motion.fold>0&&(v->visible&(BONES_MASK|MUSCLE_MASK))){
        // Keep the head and hands visible when the whole torso lowers.
        const BodyMotion *m=&follow->motion;
        float fold=m->fold*clamp((1-m->center.z)/.60f,0,1);
        Vec focus=add(m->center,turn(vec(0,.16f,0),m->pelvis/DEG));
        focus.z=(focus.z+.089f)*height;
        centre=mixV(centre,focus,fold);
        range*=1-.48f*fold;
    }
    float pitch=v->pitch*DEG;
    Vec ray=turn(vec(0,cosine(pitch),sine(pitch)),v->yaw);
    // Keep the nearest geometry in front of the renderer's 75 mm near
    // plane. Switch to optical zoom for very small isolated parts.
    float minimum=.09f+diameter*.55f;
    float fov=28;
    if(range<minimum){fov*=range/minimum;range=minimum;}
    return (View){add(centre,mul(ray,range)),centre,fov,0};
}
