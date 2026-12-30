#include "oral.h"
#include "anatomy.h"

// All coordinates are local to the head, in metres. The deformed lip
// boundary and the rigid dental arches deliberately use different frames.
typedef struct {
    Rig *rig;
    Vec centre;
    float width,aperture;
    // Each column stores floor, depth of the slit, and ceiling.
    Vec slit[33],key;
    float extent;
    // The two halves meet on the same midline. Only the lateral arch
    // bends with the estimated bony support, never with a lip pull.
    Vec bend[2];
} MouthFrame;

static void fitArch(MouthFrame *f){
    const FacialFrame *face=f->rig->face;
    if(!face||face->bone.confidence<=0)return;
    const Cranium *b=&face->bone;
    for(int i=0;i<2;i++){
        const CranialSide *side=b->side+i;
        float sign=i?1.f:-1.f;
        float width=.16f*(sign*side->body.x-17)+.09f*(b->breadth-65);
        float rise=.044f*(side->maxilla.z-face->lip.z-42);
        float depth=.21f*(side->maxilla.y-face->lip.y+6);
        f->bend[i]=mul(vec(sign*clamp(width,-1.8f,1.8f),clamp(depth,-2,2),
            clamp(rise,-.48f,.48f)),.001f*b->confidence);
    }
}
static float incident(Rig *r,Vec axis){
    return dot(normalOf(r,r->nodCos?headRotation(r,axis):axis),r->light);
}
static void measureSlit(MouthFrame *f,const FacePoint *low,const FacePoint *high,int sides){
    Rig *r=f->rig;
    f->key=vec(incident(r,vec(1,0,0))/r->scale.x,incident(r,vec(0,1,0))/r->scale.y,
        incident(r,vec(0,0,1))/r->scale.z);
    f->key=unit(f->key);
    f->extent=f->width*1.34f;
    int mid=sides/2,step=high[mid+1].posed.x>high[mid].posed.x?1:-1;
    int first=mid,last=mid;
    while(first!=0&&first!=sides&&high[first].posed.z>low[first].posed.z)first-=step;
    while(last!=0&&last!=sides&&high[last].posed.z>low[last].posed.z)last+=step;
    int i=first;
    if(i==last)return;
    for(int j=0;j<COUNT(f->slit);j++){
        float x=f->extent*(j-16)/16;
        while(i+step!=last&&high[i+step].posed.x<x)i+=step;
        float delta=high[i+step].posed.x-high[i].posed.x;
        float t=delta>0?clamp((x-high[i].posed.x)/delta,0,1):0;
        Vec a=mixV(low[i].posed,low[i+step].posed,t),b=mixV(high[i].posed,high[i+step].posed,t);
        f->slit[j]=vec(a.z,.5f*(a.y+b.y),b.z);
    }
}
static Vec column(const MouthFrame *f,float x){
    float at=clamp(16+16*x/f->extent,0,32);
    int j=minI((int)at,31);
    return mixV(f->slit[j],f->slit[j+1],at-j);
}
static float smoothStep(float x){
    x=clamp(x,0,1);
    return x*x*(3-2*x);
}
// Approximate the penumbra of the upper and lower lip under a broad
// frontal fill. This component remains when the key misses the slit.
static float softFill(const MouthFrame *f,Vec p){
    Vec lip=column(f,p.x);
    float width=.0011f+.29f*clamp(lip.y-p.y,0,.038f);
    return smoothStep(.45f+(lip.z-p.z)/width)*smoothStep(.45f+(p.z-lip.x)/width);
}
// Trace to the lip in head space. A finite key gives a broader penumbra
// at the tongue than at the incisors. Fill follows the visible solid angle.
static float throughSlit(const MouthFrame *f,Vec p,float *fill){
    Vec lip=column(f,p.x);
    float depth=clamp(lip.y-p.y,0,.05f);
    float height=clamp(lip.z-lip.x,0,.02f);
    *fill=height/(height+.0009f+.64f*depth);
    if(f->key.y<=0)return 0;
    float distance=depth/clamp(f->key.y,.12f,1);
    Vec ray=add(p,mul(f->key,distance));
    Vec hit=column(f,ray.x);
    float soft=.00058f+.23f*distance;
    return clamp(f->key.y*4,0,1)*clamp((hit.z-hit.x)/soft,0,1)
        *clamp(.5f+(ray.z-hit.x)/soft,0,1)*clamp(.5f+(hit.z-ray.z)/soft,0,1);
}
static Vertex tissue(const MouthFrame *f,Vec p,Vec n,float light,float gloss){
    Rig *r=f->rig;
    Vertex v=sample(r,p,n,0,0);
    float fill=0,key=throughSlit(f,p,&fill);
    float shine=0;
    if(gloss>0&&key>0&&v.light>0){
        Vec halfway=unit(add(r->light,unit(sub(r->eye,v.p))));
        Vec normal=normalOf(r,r->nodCos?headRotation(r,n):n);
        float u=clamp(dot(normal,halfway),0,1);
        float lobe=1+29*(1-u*u);
        shine=gloss/(lobe*lobe);
    }
    v.light=key*(clamp(v.light,0,1)*light+shine);
    // Diffuse bounce from the illuminated cheek opposite the key.
    // The top lip can block direct sun even on the front incisors.
    float side=clamp(p.x/f->width,-1,1);
    float reflected=clamp(.43f+.52f*f->key.y-.37f*f->key.x*side+.12f*v.light,0,1);
    v.bounce=ORAL_FILL+.19f+fill*(.29f+.14f*light+.27f*reflected);
    return v;
}
static void panel(Rig *r,Vertex a,Vertex b,Vertex c,Vertex d,U32 pigment){
    emit(r,a,b,c,pigment,SOLID);
    emit(r,a,c,d,pigment,SOLID);
}
// One upper support in the fixed jaw frame, shared by the visible
// lining and active tongue. Its arch narrows near the incisors.
static float palate(const MouthFrame *f,Vec p){
    float back=smoothStep((f->centre.y-p.y-.014f)/.016f);
    float x=clamp(p.x/(f->width*(.67f+.19f*back)),-1,1);
    float edge=.0035f-f->bend[p.x>0].z;
    return f->centre.z+.0068f+.0027f*back-edge*x*x;
}

// Follow the actual seam around the wet lip, soft lining, palate, floor
// and back wall. The first and last vertices coincide with the facial
// mesh, including during lateral mouth pulls and neck rotation.
static void lining(const MouthFrame *f,Vec low,Vec high,Vertex *v){
    Vec mid=mixV(low,high,.5f);
    float open=clamp((high.z-low.z)*580,0,1);
    float x=clamp(mid.x/f->width,-1,1),vault=(1-x*x)*open;
    for(int top=0;top<2;top++){
        float sign=top?1.f:-1.f;
        int j=top?0:9,d=top?1:-1;
        Vec lip=top?high:low;
        v[j]=tissue(f,lip,vec(0,1,-sign),.46f,.21f);
        float roll=open*clamp((high.z-low.z)*.115f,0,.00069f);
        Vec wet=add(lip,vec(0,-.0013f*open,-sign*roll));
        v[j+d]=tissue(f,wet,vec(0,.36f,-sign),.31f,.32f);
        Vec inside=add(lip,vec(0,-.0041f*open,sign*.0028f*vault));
        v[j+2*d]=tissue(f,inside,vec(-x,0,-sign),.16f,.09f);
        Vec roof=add(lip,vec(0,-.019f*open,sign*.010f*vault));
        if(top)roof.z+=vault*(palate(f,roof)-roof.z);
        v[j+3*d]=tissue(f,roof,vec(-x*.6f,0,-sign),.11f,0);
        Vec throat=add(lip,vec(-.30f*mid.x*open,-.038f*open,sign*.005f*vault));
        if(top)throat.z+=vault*(palate(f,throat)-throat.z);
        v[j+4*d]=tissue(f,throat,vec(-x,1,-sign),.08f,0);
        // The wall at each commissure is nearby, unlike the deep
        // pharynx visible in the centre. Return light from the folds
        // of mucosa as the two lip edges approach contact.
        float corner=1-smoothStep((high.z-low.z)*164);
        float scatter=.05f+.235f*corner;
        v[j].bounce+=.03f-.025f*corner;
        v[j+d].bounce-=.085f+.03f*corner;
        v[j+2*d].bounce+=scatter*.54f;
        v[j+3*d].bounce+=scatter*.86f;
        v[j+4*d].bounce+=scatter;
    }
}
// Elliptical dental arch. Upper teeth stay fixed to the maxilla. The
// lower arch, the gingiva and the floor of the tongue follow the hinge.
static Vec arch(const MouthFrame *f,float angle,BOOL lower){
    Vec q=f->centre;
    float span=sine(angle);
    q.x=f->width*(lower?.968f:1.f)*span;
    q.y-=(lower?.0104f:.0085f)+.034f*(1-cosine(angle));
    q.z-=lower?.00265f:.00215f;
    return add(q,mul(f->bend[span>0],span*span));
}
static Vec hinge(const MouthFrame *f,Vec p,BOOL lower){
    return lower?jawPoint(&f->rig->expression,p):p;
}
static void crown(const MouthFrame *f,float a,float b,int index,BOOL lower){
    Rig *r=f->rig;
    float sign=lower?-1.f:1.f;
    Vec left=arch(f,a,lower),right=arch(f,b,lower);
    Vec centre=mixV(left,right,.5f),axis=unit(sub(right,left));
    Vec front=vec(-axis.y,axis.x,0);
    float span=root(dot(sub(right,left),sub(right,left)))*.50f;
    float depth=index<2?.0023f:index==2?.0028f:.0037f;
    float height=(index==0?.0096f:index==1?.0082f:index==2?.0094f:.0077f)*(lower?.89f:1);
    float edge=index==1?.00044f:index==2?-.00032f:.00008f*index;
    float light=f->aperture*(lower?.74f:.94f)*clamp(1-.085f*index,.24f,1);
    U32 shade=mixColor(0x50292c,0xffedd4,(int)(256*light));
    // Rounded shoulders and narrow enamel gaps at the contacts.
    static const float section[]={.0f,.969f,1,.96f,.78f,0};
    static const float elevation[]={.0f,.025f,.29f,.68f,1,1};
    Vertex row[13];
    for(int j=0;j<COUNT(section);j++){
        Vertex prev={0},corner={0};
        for(int k=0;k<=12;k++){
            float theta=2*PI*k/12;
            float u=sine(theta),v=cosine(theta);
            float side=u*(1.44f-.44f*u*u);
            float slope=v*(1.39f-.39f*v*v);
            float z=edge+height*elevation[j];
            if(j==1||j==2)z+=(index==2?.0014f:.00023f)*side*side;
            Vec p=add(centre,add(mul(axis,side*span*section[j]),mul(front,slope*depth*section[j])));
            p.z+=sign*z;
            Vec n=add(mul(axis,u*u*u),mul(front,v*v*v));
            n.z=sign*(j<2?-.48f:j>3?.27f:.05f);
            if(lower)n=sub(jawPoint(&r->expression,add(p,n)),jawPoint(&r->expression,p));
            Vec posed=hinge(f,p,lower);
            Vertex cur=tissue(f,posed,n,.44f*light,.19f);
            // Curved enamel carries a wide reflection. Its incisal
            // edge transmits more light and the narrow contacts less.
            float fill=softFill(f,posed);
            float face=clamp(v,0,1);
            float contact=u*u*u*u;
            float band=clamp(.53f+u*f->key.x*.37f,0,1);
            float enamel=face*(1-.52f*contact)*(.079f+.091f*band);
            float edgeLoss=j<2?.128f:j>3?.062f:0;
            cur.bounce+=.013f*sine(820*centre.x)-.095f*contact-edgeLoss;
            cur.bounce+=1.1f*enamel*fill-.264f*(1-fill)-.085f*elevation[j];
            cur.bounce=clamp(cur.bounce,ORAL_FILL+.07f,ORAL_FILL+.96f);
            if(j&&k){
                U32 enamelColor=j<3?mixColor(shade,0xe1d7d0,j==1?90:47):shade;
                panel(r,corner,row[k],cur,prev,enamelColor);
            }
            if(j)corner=row[k];
            row[k]=prev=cur;
        }
    }
}
static void dentition(const MouthFrame *f,BOOL lower){
    // Two incisors, canine, two premolars and two molars per quadrant.
    static const float stops[]={0,.337f,.603f,.873f,1.112f,1.346f,1.60f,1.86f};
    for(int j=0;j<7;j++){
        crown(f,stops[j],stops[j+1],j,lower);
        crown(f,-stops[j+1],-stops[j],j,lower);
    }
    Vertex prev[2];
    for(int i=0;i<=42;i++){
        float a=(i-21)*1.86f/21;
        Vec p=arch(f,a,lower),n=vec(sine(a),cosine(a),0);
        p.z+=(lower?-1:1)*(.0066f+.0011f*sine(a*21));
        Vertex inner=tissue(f,hinge(f,add(p,mul(n,-.003f)),lower),n,.29f,.12f);
        p.z+=lower?-.0045f:.0045f;
        Vertex outer=tissue(f,hinge(f,add(p,mul(n,.0025f)),lower),n,.34f,.10f);
        if(i)panel(f->rig,prev[0],prev[1],outer,inner,0x983e45);
        prev[0]=inner;prev[1]=outer;
    }
}
static Vec tonguePoint(const MouthFrame *f,float x,float t){
    const Expression *e=&f->rig->expression;
    // Tip at t=0. The root stays deep in the pharynx while the mobile
    // front of the tongue lifts and advances behind the lower incisors.
    float tip=(1-t)*(1-t);
    Vec p=f->centre;
    p.x+=x*f->width*(.54f+.22f*t);
    p.y-=.022f-.0057f*e->tongueFront*tip+.019f*t+.007f*x*x;
    p.z+=-.0024f+.0044f*sine(PI*t)-.0040f*x*x
        +.0055f*tip*e->tongueUp-.00067f/(1+49*x*x)
        -.005f*clamp(1-9.36f*t,0,1);
    p=jawPoint(e,p);
    if(e->tipSeal<=0&&e->dorsalSeal<=0)return p;
    // Jaw rotation carries the tongue bed. Active tip and dorsum
    // then reach for the *fixed* alveolar ridge and vaulted palate.
    // Preserve the rounded leading edge and the pharyngeal attachment.
    float middle=smoothStep((1-x*x)*1.4f);
    float roll=smoothStep(12*t)*smoothStep((.43f-t)/.32f);
    float back=smoothStep((t-.22f)/.32f)*smoothStep((.96f-t)/.32f);
    float reach=middle*clamp(roll*e->tipSeal+back*e->dorsalSeal,0,1);
    float forward=f->centre.y-.0156f-.008f*x*x;
    p.y+=roll*middle*e->tipSeal*(forward-p.y);
    p.z+=reach*(palate(f,p)-p.z);
    return p;
}
static void tongue(const MouthFrame *f){
    Vertex row[21];
    for(int j=0;j<=12;j++){
        float t=j/12.f;
        Vertex prev={0},corner={0};
        for(int k=0;k<=20;k++){
            float x=(k-10)*.1f;
            Vec p=tonguePoint(f,x,t);
            Vec dx=sub(tonguePoint(f,x+.04f,t),tonguePoint(f,x-.04f,t));
            Vec dt=sub(tonguePoint(f,x,t+.04f),tonguePoint(f,x,t-.04f));
            Vec n=cross(dt,dx);
            Vertex cur=tissue(f,p,n,.36f,.31f);
            // A moist convex tip falls off toward the sulcus and
            // the two lateral margins. The lip shadows its underside.
            float crest=smoothStep(14*t)*smoothStep(1.35f-3.1f*t);
            float edge=1-smoothStep((x*x-.19f)*1.35f);
            float fill=softFill(f,p);
            float groove=1/(1+92*x*x);
            float grain=sine(78*x+19*t)*sine(59*t-18*x);
            float pad=crest*edge*(.19f+.055f*grain-.074f*f->key.x*x);
            cur.bounce+=.112f-.31f*t-.24f*x*x-.114f*groove;
            cur.bounce+=pad*(.52f+.48f*fill)-.09f*(1-fill);
            cur.bounce=clamp(cur.bounce,ORAL_FILL+.08f,ORAL_FILL+.94f);
            if(j&&k){
                panel(f->rig,corner,row[k],cur,prev,mixColor(0x49131e,0xc55e63,(int)(240*f->aperture)));
            }
            if(j)corner=row[k];
            row[k]=prev=cur;
        }
    }
}
void oralCavity(Rig *r,const FacePoint *low,const FacePoint *high,int sides,BOOL close){
    if(r->expression.jaw<=0)return;
    int mid=sides/2;
    float gap=high[mid].posed.z-low[mid].posed.z;
    MouthFrame f={r,mul(high[mid].neutral,.001f),clamp(.001f*r->features->mouth,.021f,.026f),
        clamp((gap-.00055f)/.0037f,0,1)};
    fitArch(&f);
    measureSlit(&f,low,high,sides);
    static const U32 liningColor[]={0x8b4346,0x813b41,0x752730,0x6a212b,0x621b25,
        0x6d222c,0x792d34,0x78333c,0x91434a};
    Vertex rail[2][10];
    BOOL last=FALSE;
    for(int i=1;i<=sides;i++){
        BOOL split=high[i].posed.z>low[i].posed.z;
        if(last||split){
            Vertex *a=rail[(i-1)&1],*b=rail[i&1];
            if(!last)lining(&f,low[i-1].posed,high[i-1].posed,a);
            lining(&f,low[i].posed,high[i].posed,b);
            for(int j=0;j<9;j++)panel(r,a[j],b[j],b[j+1],a[j+1],liningColor[j]);
        }
        last=split;
    }
    if(r->detail<2||gap<.00035f)return;
    dentition(&f,FALSE);
    dentition(&f,TRUE);
    tongue(&f);
    if(close){
        // Soft palate at the rear opening.
        Vec uvula=add(f.centre,vec(0,-.035f,.0058f));
        oval(r,uvula,vec(.0022f,.0028f,.0048f),0x330e15,SOLID,10,6);
    }
}
void oralStudy(Rig *rig,const Anatomy *body){
    // Same hinges, tooth spacing and tongue controls as the film mesh.
    studyHead(rig);
    float mouth=clamp(.001f*rig->features->mouth,.021f,.026f);
    MouthFrame f={rig,mul(rig->face->lip,.001f),mouth,1};
    fitArch(&f);
    f.extent=.036f;f.key=vec(0,1,0);
    for(int i=0;i<COUNT(f.slit);i++)f.slit[i]=vec(.010f-.01f*body->jaw,.076f,.08f);
    dentition(&f,FALSE);dentition(&f,TRUE);tongue(&f);
}
static BOOL palateTest(void){
    FacialFrame face={0};
    Rig r={0};
    r.face=&face;
    face.lip=vec(0,76,40);
    face.bone.breadth=65;
    face.bone.confidence=1;
    face.bone.side[0].body.x=-17;face.bone.side[1].body.x=23;
    face.bone.side[0].maxilla=vec(-16,70,82);
    face.bone.side[1].maxilla=vec(16,76,86);
    MouthFrame f={&r,vec(0,.076f,.040f),.023f,1};
    fitArch(&f);
    Vec left=arch(&f,-1,FALSE),right=arch(&f,1,FALSE);
    if(right.x+left.x<.00058f||right.y<left.y+.00065f||right.z<=left.z)return FALSE;
    // Test both oral contact sites through a moving hinge. The tip
    // must clear the central incisors and the root must stay seated.
    for(int i=0;i<=10;i++){
        Expression *e=&r.expression;
        *e=(Expression){.jaw=i*.1f};
        resolveExpression(e);
        Vec base=tonguePoint(&f,0,1),tip=tonguePoint(&f,0,.10f),back=tonguePoint(&f,0,.6f);
        e->tipSeal=1;
        Vec raised=tonguePoint(&f,0,.10f);
        if(raised.z<.0467f||raised.z<=tip.z||raised.y>=arch(&f,0,FALSE).y-.003f||
           raised.z>palate(&f,raised)+.000001f||
           tonguePoint(&f,0,.6f).z!=back.z)return FALSE;
        e->tipSeal=0;e->dorsalSeal=1;
        Vec lifted=tonguePoint(&f,0,.6f);
        if(lifted.z<.0494f||lifted.z>palate(&f,lifted)+.000001f||
           tonguePoint(&f,0,.10f).z!=tip.z||tonguePoint(&f,0,1).z!=base.z)return FALSE;
    }
    return TRUE;
}
BOOL oralTest(void){
    if(!palateTest())return FALSE;
    Rig r={0};
    MouthFrame f={&r,vec(0,.076f,.040f),.023f,1};
    f.extent=.03f;
    f.key=vec(0,1,0);
    for(int j=0;j<COUNT(f.slit);j++)f.slit[j]=vec(.037f,.076f,.043f);
    float nearFill,farFill;
    if(throughSlit(&f,vec(0,.072f,.04f),&nearFill)<.99f)return FALSE;
    f.key=vec(0,.8f,.6f);
    if(throughSlit(&f,vec(0,.053f,.04f),&farFill)>0||farFill>=nearFill)return FALSE;
    f.key=vec(0,-1,0);
    if(throughSlit(&f,vec(0,.072f,.04f),&nearFill)>0)return FALSE;
    Vec upper=arch(&f,0,FALSE),low=arch(&f,0,TRUE);
    Vec root=tonguePoint(&f,0,1),tip=tonguePoint(&f,0,0);
    r.expression.tongueFront=r.expression.tongueUp=1;
    Vec raised=tonguePoint(&f,0,0);
    if(raised.z<=tip.z||raised.y<=tip.y||raised.y>=low.y||tonguePoint(&f,0,1).z!=root.z)return FALSE;
    r.expression.jaw=1;r.expression.jawSin=sine(.096f);r.expression.jawCos=cosine(.096f);
    Vec lowered=hinge(&f,low,TRUE);
    return hinge(&f,upper,FALSE).z==upper.z&&lowered.z<low.z-.005f&&lowered.y<low.y&&
        tonguePoint(&f,0,0).z<raised.z&&arch(&f,1,FALSE).y<upper.y;
}
