#include "oral.h"
#include "anatomy.h"

// Each section is an elliptical cross-section of a continuous swept mesh.
// t is the distance along its axis; front is a shift in the sagittal plane.
typedef struct {float t,width,depth,front;} Section;
static float absF(float v){return v<0?-v:v;}
static float sq(float x){return x*x;}
static void line(Rig *r,Vec a,Vec b,float radius,U32 color){
    rod(r,a,b,radius,radius*.83f,color,SOLID,5);
}
// Compact-support falloff for sculpting the shared skin topology in metres.
static float mound(float x,float z,float width,float height){
    float t=clamp(1-sq(x/width)-sq(z/height),0,1);
    return t*t*(3-2*t);
}
static float ratio(int value){return value?value*.01f:1;}
// A rounded peak and smoothly fading shoulders avoid a flat spot at the
// nose tip or ridges where the alae meet the bridge.
static float contour(float x,float z,float width,float height){
    float d=sq(x/width)+sq(z/height);
    return 1/(1+d*(1+d*(.5f+d*.16667f)));
}
// The same millimetre measurements drive both the skin surface and the
// attached eye, nostril and lip geometry, including in profile.
static float frontShape(Rig *r,float x,float z){
    const Features *f=r->features;
    float eye=f->eyeZ*.001f,n=f->noseZ*.001f,l=f->lipZ*.001f,ax=absF(x);
    float cheek=(.0034f+.001f*f->cheekOffset)*mound(ax-.039f,z-(eye-.022f),.044f,.038f)
        -.0008f*mound(ax-.046f,z-.051f,.025f,.030f);
    float center=r->makeup?.001f*r->makeup->eyeCenter:.031f*ratio(r->shape->eyes);
    float socket=-.0056f*mound(ax-center,z-eye,.032f,.021f);
    float brow=.0026f*mound(ax-.029f,z-eye-.001f*f->brow,.041f,.018f);
    float bridge=.0106f*contour(x,z-(n+eye)*.5f,.012f,(eye-n)*.56f+.018f);
    float wing=f->wing*.001f;
    float nose=.0113f*contour(x,z-n,.005f+wing*.27f,.011f)
        +.0063f*contour(ax-wing*.69f,z-n+.005f,.47f*wing,.0078f);
    float philtrum=.0008f*mound(ax-.003f,z-(l+n)*.5f,.0027f,.011f);
    float mouth=.0085f*mound(x,z-l-.003f,.04f,.030f)
        -.0022f*mound(x,z-l+.014f,.023f,.009f)+.0037f*mound(x,z-.017f,.027f,.015f);
    float chin=.001f*f->chinOffset*mound(x,z-.016f,.046f,.029f);
    // A shallow crease joining the nostril and cheek and dimples at the
    // two mouth corners follow the measured width during articulation.
    chin-=.00094f*contour(ax-f->mouth*.001f,z-l,.004f,.005f);
    cheek-=.00085f*contour(ax-.021f+.48f*(z-n+.012f),z-n+.012f,.006f,.017f);
    return cheek+socket+brow+(bridge+nose)*ratio(r->shape->nose)+mouth+philtrum+chin;
}
// Smooth through the jaw, cheek and brow profiles with cubic Hermite segments.
static Section headSection(Rig *rig,float z,int longHair){
    static const Section face[]={
        {-.003f,.006f,.012f,.041f},{.001f,.019f,.025f,.037f},{.01f,.032f,.039f,.030f},
        {.026f,.043f,.055f,.014f},{.046f,.052f,.069f,.001f},{.068f,.061f,.081f,-.009f},
        {.093f,.067f,.09f,-.015f},{.116f,.069f,.092f,-.017f},{.137f,.071f,.093f,-.016f},
        {.165f,.072f,.092f,-.017f},{.188f,.068f,.087f,-.018f},{.215f,.048f,.067f,-.018f},
        {.232f,.006f,.008f,-.018f}
    };
    int k=1;
    while(k<COUNT(face)-1&&face[k].t<z)k++;
    Section u=face[k-1],v=face[k];
    float w=clamp((z-u.t)/(v.t-u.t),0,1);
    Section a=face[maxI(k-2,0)],b=face[minI(k+1,COUNT(face)-1)];
    float m=w*w*(3-2*w);
    float l=w*sq(1-w)*(v.t-u.t)/(v.t-a.t);
    float r=w*w*(w-1)*(v.t-u.t)/(b.t-u.t);
    float rx=u.width+m*(v.width-u.width)+l*(v.width-a.width)+r*(b.width-u.width);
    float ry=u.depth+m*(v.depth-u.depth)+l*(v.depth-a.depth)+r*(b.depth-u.depth);
    float cy=u.front+m*(v.front-u.front)+l*(v.front-a.front)+r*(b.front-u.front);
    if(!longHair&&z<.083f)rx+=.003f*mound(0,z-.04f,1,.045f);
    rx+=.0046f*mound(0,z-.042f,1,.038f);
    float jaw=ratio(rig->shape->jaw)-1;
    if(rig->makeup&&jaw>0){
        float spread=clamp(jaw*8,0,1);
        rx+=spread*.0031f*mound(0,z-.032f,1,.041f);
        rx+=jaw*.014f*mound(0,z-.045f,1,.050f);
    }else rx*=1+jaw*mound(0,z-.038f,1,.058f);
    if(rig->makeup&&rig->makeup->cropped){
        // Round the mandibular angle without producing a notch just
        // above it on wide jaw settings.
        rx-=.0027f*mound(0,z-.044f,1,.055f);
        rx-=.0015f*mound(0,z-.029f,1,.033f);
    }
    return (Section){z,rx,ry,cy};
}
static Vec onFace(Rig *r,float x,float z,float raised,int longHair){
    Section p=headSection(r,z,longHair);
    float lateral=sq(x/p.width);
    float y=p.front+root(clamp(1-lateral,0,1))*p.depth*(1+.17f*lateral);
    return vec(x,y+frontShape(r,x,z)+raised,z);
}
static Vec headPoint(Rig *r,float a,float z,int longHair){
    Section p=headSection(r,z,longHair);
    float x=sine(a)*p.width,y=p.front+cosine(a)*p.depth;
    if(cosine(a)>0)y+=frontShape(r,x,z)+p.depth*cosine(a)*.17f*sq(sine(a));
    return vec(x,y,z);
}
static void headMesh(Rig *r,int longHair,U32 skin,int detail){
    // A denser patch through the nose and eyes; no attached nose primitive.
    int sides=detail==2?88:detail?40:20,rows=detail==2?72:detail?28:16;
    Vertex prior[89];
    for(int j=0;j<=rows;j++){
        float z=-.003f+.235f*(float)j/rows;
        Vertex left={0},corner={0};
        for(int i=0;i<=sides;i++){
            float a=((float)i/sides-.5f)*2*PI;
            if(detail)a-=.57f*sine(a);
            Vec p=headPoint(r,a,z,longHair);
            Vec du=sub(headPoint(r,a+.048f,z,longHair),headPoint(r,a-.048f,z,longHair));
            Vec dv=sub(headPoint(r,a,z+.0035f,longHair),headPoint(r,a,z-.0035f,longHair));
            Vertex v=sample(r,p,cross(dv,du),p.x*5.f,z*5.f);
            float e=r->features->eyeZ*.001f,n=r->features->noseZ*.001f;
            float x=absF(p.x);
            if(p.y>.02f){
                v.bounce-=.114f*mound(x-.031f,z-e,.033f,.022f);
                v.bounce+=.041f*mound(x-.034f,z-e+.025f,.025f,.014f);
                v.bounce+=.032f*mound(x,z-.018f,.024f,.014f);
                v.bounce-=.049f*mound(x-.031f,z-e+.011f,.025f,.007f);
                v.bounce-=.042f*mound(x-.02f,z-n+.004f,.007f,.008f);
                v.bounce-=.042f*mound(x-.011f,z-n-.008f,.007f,.026f);
                v.bounce+=.042f*mound(x,z-n-.015f,.008f,.028f);
                v.bounce+=.069f*mound(x,z-n,.007f,.007f);
                v.bounce-=.105f*mound(x,z-n+.010f,.016f,.008f);
                v.bounce-=.16f*contour(x-r->features->wing*.00054f,z-n+.0075f,.0036f,.0026f);
                v.bounce-=.036f*mound(x-.047f,z-.059f,.026f,.023f);
                if(!longHair)v.bounce-=.085f*clamp((.031f+x*.54f-z)*80,0,1);
            }
            if(i&&j){
                // A diffuse flush over the cheekbone. Use the same
                // tint for both triangles of a patch.
                float flush=p.y>.02f?mound(x-.04f,z-.086f,.038f,.028f):0;
                float lips=p.y>.02f?mound(x,z-.001f*r->features->lipZ,.035f,.016f):0;
                float shadow=p.y>.02f?mound(x-.033f,z-e,.029f,.018f):0;
                U32 tint=mixColor(skin,0xb24b40,(int)(30*flush+16*lips+22*shadow))|SKIN;
                int surface=detail==2?PORE:SOLID;
                emit(r,corner,prior[i],v,tint,surface);
                emit(r,corner,v,left,tint,surface);
            }
            if(j)corner=prior[i];
            prior[i]=v;left=v;
        }
    }
}
// On fitted actors the neutral face itself carries the lids and lips. The
// neutral XYZ is a three-component texture coordinate, retained as the
// vertices move. Splitting the ring at the lip seam opens an actual gap.
static Vec neutralPoint(Rig *r,float a,float z,int longHair){
    Vec q=headPoint(r,a,z,longHair);
    const Features *f=r->features;
    float x=absF(q.x),l=f->lipZ*.001f,n=f->noseZ*.001f,e=f->eyeZ*.001f;
    if(q.y>.012f){
        float eye=x-.001f*r->makeup->eyeCenter;
        q.y+=.0051f*contour(eye,z-e,.017f,.010f);
        q.y+=.004f*contour(x,z-n,.014f,.014f)+.0033f*contour(x,z-n-.016f,.016f,.027f);
        float wing=f->wing*.001f;
        q.y+=.0019f*contour(x-.79f*wing,z-n+.005f,.0043f,.0047f)
            -.0014f*contour(x-.56f*wing,z-n+.008f,.0032f,.0024f);
        float lip=.001f*f->lip;
        float width=.001f*f->mouth;
        float bow=.0014f*contour(x-.005f,0,.0037f,1);
        q.y+=.006f*contour(x,z-l-.25f*lip-bow,width*.78f,.40f*lip)
            +.0063f*contour(x,z-l+.41f*lip,width*.79f,.44f*lip);
        q.y+=.010f*contour(x,z-.016f,.034f,.017f);
    }
    // Blend the bottom of the jaw into the underside of the chin.
    if(z<.040f)q.z+=.008f*clamp((.05f-q.y)*22,0,1)*sq(1-z/.040f);
    return q;
}
static float eased(float t){t=clamp(t,0,1);return t*t*(3-2*t);}
typedef struct {float shift,width,ceiling,weight;} Correction;
// Fit one sagittal section before articulation. Apply a narrower correction
// at the nasal bridge than at the lips and chin. Every point in a ring uses
// the same residual, including the finite-difference samples for normals.
static Correction sectionFit(Rig *r,float z,int longHair){
    const Makeup *m=r->makeup;
    const ProfileTrace *p=&m->trace;
    float t=(m->eye-z*1000)/(m->eye+3);
    if(!p->rows||t<-.18f||t>=1)return (Correction){0};
    float row=clamp(t*p->rows,0,p->rows-.001f);
    int j=(int)row;
    // A linear interpolation of digitised rows produces a visible kink in
    // the normals every 1-2 mm. Cubic B-splines preserve a continuous slope.
    float u=row-j,v=1-u;
    float x=(p->edge[maxI(j-1,0)]*v*v*v+p->edge[j]*(4-6*u*u+3*u*u*u)
        +p->edge[j+1]*(4-6*v*v+3*v*v*v)+p->edge[minI(j+2,p->rows)]*u*u*u)/6;
    // A traced profile starts at the bridge. Extending its first
    // sample as a flat line into the forehead creates a horizontal
    // crease where the trace begins. Ease into the measured slope.
    x=p->edge[0]+(x-p->edge[0])*eased(t/.065f);
    float depth=80+(x-p->edge[0])*m->length/p->rows;
    depth+=m->noseAdjust*mound(0,t-p->tip,1,.23f);
    depth+=m->chinAdjust*mound(0,t-.86f,1,.22f);
    float base=neutralPoint(r,0,z,longHair).y;
    float shift=clamp(.001f*depth-base,-.019f,.022f);
    float fade=eased((t+.20f)/.20f)*eased((1-t)/.046f);
    float width=.019f+.011f*eased((t-.36f)/.23f)+.019f*eased((t-.63f)/.26f);
    return (Correction){shift,width,base+shift,fade};
}
static Vec fittedPoint(Rig *r,float a,float z,int longHair,Correction fit){
    Vec q=neutralPoint(r,a,z,longHair);
    if(fit.weight>0&&q.y>.012f){
        float v=q.y+fit.shift*mound(q.x,0,fit.width,1);
        // A deep nasal notch may otherwise expose the old surface around
        // the midline. Keep a rounded falloff around the fitted contour.
        float cap=fit.ceiling-sq(q.x)*1.95f;
        float blend=.0045f*eased(absF(q.x)/.012f);
        if(v>=cap+blend)v=cap;
        else if(v>cap-blend)v-=sq(v-cap+blend)/(.000001f+4*blend);
        q.y+=fit.weight*(v-q.y);
    }
    return q;
}
// Measure the support of the current neutral surface, including the
// profile-constrained nose and chin, before fitting the two other views.
typedef struct {Rig *rig;int longHair;} FitContext;
static void measureRow(void *context,float t,Vec *arc){
    const FitContext *c=context;
    Rig *r=c->rig;
    float z=.001f*(r->makeup->eye-t*(r->makeup->eye+3));
    Correction fit=sectionFit(r,z,c->longHair);
    for(int j=0;j<=FIT_ARC;j++)
        arc[j]=mul(fittedPoint(r,j*(.5f*PI/FIT_ARC),z,c->longHair,fit),1000);
}
// Finer relief in anatomical coordinates. The photographed sagittal
// contour still owns the centreline. All measurements here are mm.
static float anatomy(const Features *f,float x,float z,float eyeCenter){
    float n=z-f->noseZ,l=z-f->lipZ,h=z-f->eyeZ;
    float wing=(float)f->wing,width=(float)f->mouth,depth=0;
    if(x<32&&n>-24&&n<42){
        // A continuous nasal wall joins the paired domes, the alar rim
        // and a recessed opening on either side of the columella.
        float a=x/wing;
        float arch=n+8.6f-2.6f*(a-.55f);
        depth+=1.4f*contour(a-.27f,n+.1f,.27f,5.6f);
        depth-=1.9f*contour(a-.56f,n+1.6f,.16f,4.6f);
        depth+=2.55f*contour(a-.86f,n+5.5f,.22f,4.0f);
        depth-=3.8f*contour(a-.62f,arch,.24f,1.94f);
        depth-=1.45f*contour(a-1.05f+.0038f*sq(n+5),n+5,.137f,5.4f);
        depth-=1.08f*contour(a-.35f,n+10,.22f,3.8f);
        depth-=1.18f*contour(x-9.8f-.125f*n,n-12,4.5f,14);
    }
    if(x<37&&l>-25&&l<29){
        float u=x/width;
        float lip=f->lip*(1-.45f*clamp(u*u,0,1));
        float bow=.94f*contour(u-.27f,0,.19f,1);
        float join=l+.65f-1.6f*u*u+.63f*bow;
        float span=eased((1.06f-u)*3.4f);
        // Philtral columns, Cupid's bow, lip contact groove and lower
        // tubercles taper independently as they approach the corners.
        depth+=.97f*contour(x-3.4f+.094f*(l-12),l-13,1.95f,6.3f);
        depth+=span*(1.44f*contour(u-.34f,join-.32f*lip-bow,.31f,2.85f)
            -1.30f*contour(0,join,1,1.64f)
            +1.05f*contour(u-.31f,join+.34f*lip,.42f,3.06f));
        depth-=1.34f*contour(u-.96f,join,.156f,3.02f);
        depth-=.65f*contour(u-.57f,l+11.6f-4*u*u,.51f,4.5f);
        depth+=1.04f*contour(x-14,l+20,11,7.5f);
    }
    if(h>-64&&h<36){
        float orbit=x-eyeCenter;
        // The lower margin blends into the cheek on a shallow ramp.
        // Keep a medial groove without stamping a second dark fold on
        // the photographed lid. Fit its height to the actor's aperture.
        float opening=clamp((f->lid-6)/6.f,0,1);
        float rim=h+10.6f+2.4f*opening-.012f*sq(orbit);
        depth-=(.18f+.16f*opening)*contour(orbit+7,rim,13.8f,5.2f);
        depth+=(1.15f+.18f*opening)*contour(orbit-9,h+20-.28f*orbit,17,14.5f);
        depth-=1.01f*contour(orbit-13,h+44,16,16);
        depth+=1.06f*contour(orbit+6,h-f->brow+.018f*sq(orbit),20,6);
    }
    return depth*eased(x/5.6f)*eased((x<56?56-x:0)*.1f);
}
// The neutral pose is shared by every camera. Width has a zero derivative
// at the midline, relief vanishes on both axes. The nose and frontal
// silhouette therefore stay anchored as the diagonal sections change.
static Vec neutralSurface(Rig *r,float a,float z,int longHair,float local,Vec d,Correction fit){
    const Makeup *m=r->makeup;
    if(!m)return headPoint(r,a,z,longHair);
    const Features *f=r->features;
    Vec rest=fittedPoint(r,a,z,longHair,fit);
    float k=sq(sine(a)),fore=eased((cosine(a)+.55f)/.55f);
    rest.x+=k*fore*(rest.x>0?d.x:-d.y);
    if(cosine(a)>0){
        float x=absF(rest.x);
        float eye=absF(x-m->eyeCenter*.001f);
        float orbit=contour(eye,z-f->eyeZ*.001f,.020f,.014f);
        float cheek=contour(x-.034f,z-f->eyeZ*.001f+.024f,.029f,.023f);
        float fold=contour(x-.018f-.37f*(f->noseZ*.001f-z),z-f->lipZ*.001f-.016f,.0045f,.016f);
        float y=4*k*(1-k)*d.z;
        // Protect the globes from a large cheek correction. Form the
        // lower orbital rim, upper cheek and nasolabial transition.
        y=y*(1-.65f*orbit)+.00145f*cheek-.00066f*fold;
        y+=local*(1-.82f*orbit);
        // Let the lateral lip recede gradually towards the commissure.
        // The profile remains pinned in the sagittal plane.
        float lip=contour(x-.011f,z-.001f*f->lipZ,.012f,.0023f);
        y-=.00125f*lip;
        y*=eased((rest.y-.014f)/.032f)*eased(x/.018f);
        if(fit.weight>0&&y>0)y*=eased((fit.ceiling-rest.y)/.005f);
        rest.y+=y;
        float relief=.001f*anatomy(f,x*1000,z*1000,m->eyeCenter);
        if(relief>0&&fit.weight>0)relief*=eased((fit.ceiling-rest.y)/.0038f);
        rest.y+=relief*eased((rest.y-.022f)*38);
    }
    return rest;
}
static Vec restPoint(Rig *r,float a,float z,int longHair,float t,Vec d,Correction fit){
    float local=r->makeup&&cosine(a)>0?depthCorrection(r->makeup->surface,sine(a),t):0;
    return neutralSurface(r,a,z,longHair,local,d,fit);
}
// Invert the same surface that will be skinned. The initial section
// alone omits the anatomical detail and overstates motion near the orbit,
// profile cap and temples. Estimate the local response in a 1 mm bracket.
static void measureGrid(void *context,const FaceSurface *fit,float t,Vec *samples){
    const FitContext *c=context;
    Rig *r=c->rig;
    float z=.001f*(r->makeup->eye-t*(r->makeup->eye+3));
    Correction section=sectionFit(r,z,c->longHair);
    Vec d=surfaceAdjustment(fit,t);
    for(int i=0;i<=RELIEF_HALF;i++){
        float lo=0,hi=.5f*PI;
        float k=(float)i/RELIEF_HALF;
        for(int j=0;j<16;j++){
            float mid=.5f*(lo+hi);
            if(sine(mid)<k)lo=mid;else hi=mid;
        }
        for(int sign=-1;sign<=1;sign+=2){
            float a=i?sign*.5f*(lo+hi):0;
            Vec point=neutralSurface(r,a,z,c->longHair,0,d,section);
            float before=neutralSurface(r,a,z,c->longHair,-.0005f,d,section).y;
            float after=neutralSurface(r,a,z,c->longHair,.0005f,d,section).y;
            samples[RELIEF_HALF+sign*i]=vec(1000*point.x,1000*point.y,clamp(1000*(after-before),0,1));
        }
    }
}
// Sample the same fitted surface as the film at a fixed lateral position.
// Solve X independently on each side, including the measured width residual.
// This is done once per actor pose, independent of camera tessellation.
static Vec landmark(Rig *r,int hair,float x,float h){
    float z=.001f*h;
    float t=(r->features->eyeZ-h)/(r->features->eyeZ+3.f);
    Vec d=surfaceAdjustment(r->makeup?r->makeup->surface:NULL,t);
    float sign=x<0?-1.f:1.f;
    float w=headSection(r,z,hair).width,bias=x<0?d.y:d.x;
    float low=0,high=.5f*PI;
    for(int i=0;i<12;i++){
        float a=.5f*(low+high),k=sine(a);
        if(k*(w+k*bias)<.001f*absF(x))low=a;else high=a;
    }
    float a=x?sign*.5f*(low+high):0;
    Correction fit=r->makeup?sectionFit(r,z,hair):(Correction){0};
    return mul(restPoint(r,a,z,hair,t,d,fit),1000);
}
// Fit the four orbital supports independently. The quadratic centre
// interpolates all four samples without a tangent break at a quadrant.
Vec orbitalRim(const CranialSide *s,float u,float v){
    Vec across=add(mul(s->lateral,u*u+u),mul(s->medial,u*u-u));
    Vec vertical=add(mul(s->roof,v*v+v),mul(s->floor,v*v-v));
    return mul(add(across,vertical),.5f);
}
static float distanceMM(Vec a,Vec b){
    Vec d=sub(a,b);
    return root(dot(d,d));
}
// Project local skin samples inward along the measured cheek slope.
// Soft tissue thickness is a bounded prior; a silhouette alone cannot
// determine a person's bone depth. All fits use the neutral mesh.
static Vec subdermal(Vec centre,Vec inner,Vec outer,float k,float depth){
    Vec d=sub(outer,inner);
    Vec normal=unit(vec(-k*d.y,k*d.x,0));
    return sub(centre,mul(normal,depth));
}
static void fitBone(Rig *r,int hair,FacialFrame *face){
    const Features *f=r->features;
    const Makeup *m=r->makeup;
    Cranium *bone=&face->bone;
    memset(bone,0,sizeof *bone);
    const FaceSurface *surface=m?m->surface:NULL;
    float eye=m?m->eyeCenter:31*ratio(r->shape->eyes);
    float height=(float)f->eyeZ,lip=(float)f->lipZ;
    // Preserve the physical spans used for confidence as sampling changes.
    // Profile observations still count image rows, independent of FIT_ROWS.
    float spacing=40.f/(FIT_ROWS-1);
    float weight=surface?.38f+.24f*clamp(surface->rows[0]*spacing/23.f,0,1)
        +.19f*clamp(surface->rows[1]*spacing/15.f,0,1)+.19f*clamp(surface->rows[2]/48.f,0,1):0;
    bone->confidence=weight;
    face->lip=landmark(r,hair,0,lip);
    face->nasal=add(landmark(r,hair,0,(float)f->noseZ),vec(0,-12,3));
    face->chin=add(landmark(r,hair,0,.38f*lip),vec(0,-11,0));
    float jawH=clamp(.71f*lip+weight*(.12f*(height-lip-70)+2),23,39);
    Section hinge=headSection(r,.001f*(height-21),hair);
    face->hinge=vec(0,1000*hinge.front,clamp(height-21,78,102));
    for(int j=0;j<2;j++){
        float k=j?1.f:-1.f;
        FaceSide *s=face->side+j;
        CranialSide *b=bone->side+j;
        Vec upper=landmark(r,hair,k*(eye+9),height-23);
        Vec lower=landmark(r,hair,k*(f->mouth+10),lip+13);
        Vec corner=landmark(r,hair,k*f->mouth,lip);
        Vec centre=landmark(r,hair,k*eye,height);
        Vec temple=landmark(r,hair,90*k,height-20);
        Vec gonion=landmark(r,hair,90*k,jawH);
        s->orbit=add(centre,vec(0,-9,0));
        s->temple=add(temple,vec(-12*k,0,0));
        s->angle=add(gonion,vec(-10*k,0,2));
        s->highPad=add(upper,vec(-4*k,0,-5));s->lowPad=lower;
        s->highDepth=clamp(5+.28f*f->cheekOffset+.10f*(upper.y-s->orbit.y-5),2.4f,8);
        s->lowDepth=clamp(4+.12f*(absF(s->angle.x)-36)+.06f*(lower.y-corner.y),2,7);
        float inner=clamp(eye-.63f*f->wing,16,23),outer=clamp(.55f*(k*temple.x-eye),16,23);
        float rise=clamp(.48f*f->brow+.88f*f->lid,14,21);
        float fall=clamp(.39f*(height-f->noseZ),14,21);
        b->medial=add(landmark(r,hair,k*(eye-inner),height-1),vec(0,-10,0));
        b->lateral=add(landmark(r,hair,k*(eye+outer),height+2),vec(-k,-9,0));
        b->roof=add(landmark(r,hair,k*eye,height+rise),vec(0,-8,0));
        b->floor=add(landmark(r,hair,k*eye,height-fall),vec(0,-5-s->highDepth,0));
        Vec inside=landmark(r,hair,k*(eye+2),height-23);
        Vec outside=landmark(r,hair,k*(eye+16),height-23);
        Vec malar=subdermal(upper,inside,outside,k,5+s->highDepth);
        s->malar=mixV(add(upper,vec(-k*4,-9,-1)),malar,weight);
        b->maxilla=add(landmark(r,hair,k*(f->wing+1),f->noseZ+9.f),vec(0,-7,0));
        Vec body=landmark(r,hair,k*.82f*f->mouth,.51f*lip);
        b->body=add(body,vec(-2*k,-11-s->lowDepth,1));
        // Follow the mandibular border inwards as the ramus thickens.
        Vec angle=landmark(r,hair,.88f*gonion.x,jawH);
        Vec hingeSide=landmark(r,hair,.91f*temple.x,height-20);
        float inset=clamp(5+.71f*s->lowDepth,6,11);
        s->angle=mixV(s->angle,add(gonion,vec(-k*inset,.20f*(angle.y-gonion.y),2)),weight);
        s->temple.y+=weight*(hingeSide.y-temple.y)*.10f;
        b->arch=mixV(s->temple,s->malar,.53f);
        b->arch.x+=k*clamp((k*temple.x-k*b->arch.x)*.45f,2,8);
        b->arch.z+=2;
        b->thickness=clamp(.53f*inset+.08f*distanceMM(b->arch,s->angle),6,11);
    }
    float half=.5f*(face->side[1].temple.x-face->side[0].temple.x);
    bone->breadth=clamp(half+8,54,76);
    float brow=.5f*(bone->side[0].roof.y+bone->side[1].roof.y);
    bone->depth=clamp((brow-59)*.44f,-5,5)*weight;
    // A single axis through both sides keeps the jaw and teeth rigid.
    float axisY=.5f*(face->side[0].temple.y+face->side[1].temple.y);
    face->hinge.y+=weight*(axisY-face->hinge.y);
    face->hinge.z+=weight*clamp(.12f*(height-lip-72),-2,2);
}
static void recruitJaw(const Expression *e,FacialFrame *face){
    for(int j=0;j<2;j++){
        CranialSide *b=face->bone.side+j;
        Vec angle=face->side[j].angle;
        Vec posed=mul(jawPoint(e,mul(angle,.001f)),1000);
        b->length=distanceMM(b->arch,angle);
        b->centre=mixV(b->arch,angle,.51f);
        b->axis=unit(sub(angle,b->arch));
        float force=clamp(.86f*e->press+.34f*e->exertion+.18f*e->startle,0,1)*(1-clamp(e->jaw,0,1));
        float stretch=distanceMM(b->arch,posed)/clamp(b->length,10,120);
        // A stretching belly loses cross section. Compression against
        // the teeth adds an isometric component at nearly fixed length.
        b->bulge=clamp(b->thickness*(1/root(clamp(stretch,.7f,1.45f))-1+.19f*force),-1.4f,2.1f);
    }
}
static Vec masseter(const FacialFrame *face,Vec rest,Vec posed){
    if(!face->bone.confidence||rest.z<.017f||rest.z>.114f||absF(rest.x)<.026f)return posed;
    const CranialSide *b=face->bone.side+(rest.x>0);
    Vec d=sub(mul(rest,1000),b->centre);
    float along=dot(d,b->axis);
    Vec radial=sub(d,mul(b->axis,along));
    float w=eased(1-sq(along/(.62f*b->length))-dot(radial,radial)/sq(18+b->thickness));
    w*=eased((absF(rest.x)-.026f)/.014f)*eased((rest.z-.017f)/.013f)*eased((.114f-rest.z)/.018f);
    float k=rest.x>0?1.f:-1.f;
    Vec normal=unit(vec(k,clamp(radial.y*.037f,-.42f,.66f),0));
    return add(posed,mul(normal,.001f*w*b->bulge*face->bone.confidence));
}
// Fingerprint the neutral attachments before the jaw is articulated.
static U32 cranialDigest(const FacialFrame *face){
    return digest(&face->bone,sizeof face->bone)^digest(&face->hinge,sizeof(Vec))
        ^digest(&face->side[0].angle,sizeof(Vec))^digest(&face->side[1].angle,sizeof(Vec));
}
// Rows turned up towards the ramus reach the traced profile on the
// sides before they reach it in the middle. At the neck seam this made
// two forward ridges which descended with the opening jaw. Carry the
// row's own sagittal support outwards over the floor of the mouth.
static Vec chinFloor(Vec rest,float angle,float weight,float breadth,float axis){
    float w=weight*eased((1.25f-absF(angle))/.55f);
    float y=axis-.38f*clamp(axis-.053f,0,.032f)*sq(angle);
    rest.x+=w*(breadth*.00048f*sine(angle)-rest.x);
    rest.y+=w*(y-rest.y);
    return rest;
}
static void attachMuscles(Rig *r,int hair,FacialFrame *face);
static void cheekLayers(Rig *r,int hair);
// A one-sided width measurement must propagate into that side's
// mandibular attachment without moving the other side. A change of
// camera or effort must leave the fitted orbital scaffold untouched.
BOOL craniumTest(void){
    static FaceSurface surface;
    static Rig r;
    static Makeup m;
    Features f={111,10,15,70,14,36,23,12,0,0};
    Shape shape={0};
    FacialFrame neutral,loaded;
    memset(&surface,0,sizeof surface);memset(&r,0,sizeof r);
    m.eye=111;m.eyeCenter=31;m.surface=&surface;
    r.makeup=&m;r.shape=&shape;r.features=&f;
    surface.rows[0]=28;surface.rows[1]=22;surface.rows[2]=56;
    fitBone(&r,0,&neutral);
    for(int j=0;j<FIT_ROWS;j++)surface.delta[j].x=3;
    fitBone(&r,0,&loaded);
    float shift=loaded.side[1].angle.x-neutral.side[1].angle.x;
    if(shift<2||distanceMM(neutral.side[0].angle,loaded.side[0].angle)>.001f)return FALSE;
    for(int j=0;j<2;j++){
        const CranialSide *b=loaded.bone.side+j;
        if(distanceMM(orbitalRim(b,0,1),b->roof)>.001f||
            distanceMM(orbitalRim(b,-1,0),b->medial)>.001f||
            distanceMM(b->roof,b->floor)<26)return FALSE;
    }
    U32 id=cranialDigest(&loaded);
    r.eye=vec(1,0,0);r.expression.press=1;
    fitBone(&r,0,&loaded);
    if(id!=cranialDigest(&loaded))return FALSE;
    recruitJaw(&r.expression,&loaded);
    Vec p=mul(add(loaded.bone.side[1].centre,vec(7,0,0)),.001f);
    Vec tense=masseter(&loaded,p,p);
    float lift=1000*(tense.x-p.x);
    Vec fixed=vec(0,.08f,.036f);
    if(lift<.42f||lift>2.11f||distanceMM(fixed,masseter(&loaded,fixed,fixed)))return FALSE;
    r.expression.press=0;recruitJaw(&r.expression,&loaded);
    if(distanceMM(p,masseter(&loaded,p,p))>1.e-7f)return FALSE;
    // Both edges of the submental arc must recede through a full
    // opening, even where the underlying profile has a forward peak.
    Expression open={.jaw=1,.hinge=mul(loaded.hinge,.001f)};
    resolveExpression(&open);
    Vec mid=jawPoint(&open,vec(0,.063f,-.003f));
    for(int sign=-1;sign<=1;sign+=2){
        Vec ridge=vec(.011f*sign,.074f,.001f);
        Vec rim=chinFloor(ridge,sign*.51f,1,loaded.bone.breadth,.063f);
        Vec drop=jawPoint(&open,rim);
        if(drop.x*sign<.012f||drop.y>=mid.y||drop.z<=mid.z||rim.z!=ridge.z||
           distanceMM(ridge,chinFloor(ridge,sign*.51f,0,loaded.bone.breadth,.063f)))return FALSE;
    }
    // Exercise the actual fit, expression and interpolation together.
    // A change in camera/mesh detail must not alter a single sample.
    r.expression=open;
    attachMuscles(&r,0,&loaded);
    cheekLayers(&r,0);
    U32 first=digest(m.pads,sizeof *m.pads);
    float peak=0,chin=0;
    if(m.pads->elements<2500||m.pads->elements>=12*(PAD_U-1)*(PAD_V-1))return FALSE;
    for(int j=0;j<2;j++){
        float high=0;
        for(int i=0;i<PAD_N;i++){
            PadResponse v=m.pads->sample[i];
            float mm=root(dot(v.offset,v.offset));
            if(!(mm<1.1f&&absF(v.compression)<=.22f))return FALSE;
            if((i%PAD_U>PAD_U/2)==j&&mm>high)high=mm;
            if(i%PAD_U==PAD_U/2&&i/PAD_U<4&&mm>chin)chin=mm;
        }
        if(high<.02f||dot(m.pads->sample[0].offset,m.pads->sample[0].offset))return FALSE;
        if(high>peak)peak=high;
    }
    if(chin<.001f)return FALSE;
    r.expression=(Expression){0};resolveExpression(&r.expression);
    attachMuscles(&r,0,&loaded);cheekLayers(&r,0);
    if(first==digest(m.pads,sizeof *m.pads))return FALSE;
    r.expression.muscle[1].frontalis=.92f;
    r.expression.muscle[1].levator=.85f;
    r.expression.flare=.7f;
    attachMuscles(&r,0,&loaded);cheekLayers(&r,0);
    Vec brow=samplePad(m.pads,31,132).offset,wing=samplePad(m.pads,16,63).offset;
    if(dot(brow,brow)<1.e-6f||dot(wing,wing)<1.e-6f)return FALSE;
    r.expression=open;r.detail=2;r.eye=vec(-2,0,1);
    attachMuscles(&r,0,&loaded);cheekLayers(&r,0);
    if(first!=digest(m.pads,sizeof *m.pads))return FALSE;
    WCHAR line[128];
    wsprintfW(line,L"Cheek: %d fitted cells, opening peak %d um, chin %d um, replay PASS\r\n",
        m.pads->elements,(int)(peak*1000),(int)(chin*1000));
    r.face=NULL;m.pads=NULL;
    logLine(line);
    wsprintfW(line,L"Cranium: unilateral ramus shift %d um, masseter rise %d um\r\n",
        (int)(shift*1000),(int)(lift*1000));
    logLine(line);
    return TRUE;
}
void prepareHead(Rig *r,int hair,FacialFrame *face){
    if(r->makeup){
        FitContext ctx={r,hair};
        r->makeup->surface=reconstruct(r->makeup,r->shape,measureRow,measureGrid,&ctx);
    }
    fitBone(r,hair,face);
    if(r->makeup)r->makeup->skullId=cranialDigest(face);
    attachMuscles(r,hair,face);
}
static void attachMuscles(Rig *r,int hair,FacialFrame *face){
    r->expression.hinge=mul(face->hinge,.001f);
    recruitJaw(&r->expression,face);
    const Features *f=r->features;
    for(int j=0;j<2;j++){
        float k=j?1.f:-1.f;
        Vec corner=landmark(r,hair,k*f->mouth,(float)f->lipZ);
        Vec lip=landmark(r,hair,k*.48f*f->mouth,f->lipZ+6.f);
        attachLines(face->side+j,corner,lip,face->bone.side[j].maxilla,&r->expression);
    }
    r->face=face;
}
// Sample the calibrated neutral cheek in a fixed chart. Film, inspection
// and close-up cameras all solve the same material points in millimetres.
static void cheekLayers(Rig *r,int hair){
    const Features *f=r->features;
    // As with the cervical bridge, a binding lives until the actor's
    // synchronous raster pass completes. Refill all samples per actor.
    static CheekField scratch;
    CheekField *field=&scratch;
    r->makeup->pads=field;
    field->rowsPerMM=(PAD_V-1)/clamp(f->eyeZ+59.f-PAD_BASE,148,192);
    static Vec rest[PAD_N],posed[PAD_N];
    for(int j=0;j<PAD_V;j++)for(int i=0;i<PAD_U;i++){
        int at=j*PAD_U+i;
        float x=(float)((i-PAD_U/2)*PAD_STEP),z=PAD_BASE+j/field->rowsPerMM;
        Vec q=landmark(r,hair,x,z);
        Vec neutral=mul(q,.001f);
        Vec pose=expressPoint(&r->expression,r->face,neutral,.001f*z,z<f->lipZ,
                              f,r->makeup->eyeCenter,1);
        rest[at]=q;
        posed[at]=mul(masseter(r->face,neutral,pose),1000);
    }
    solvePad(field,r->face,&r->expression,f,rest,posed,r->makeup->eyeCenter);
}
static void facialRing(Rig *r,FacePoint *ring,int sides,float z,int longHair,float opening,BOOL lower){
    const Makeup *m=r->makeup;
    const Features *f=r->features;
    float t=(f->eyeZ-z*1000)/(f->eyeZ+3.f);
    Vec d=surfaceAdjustment(m?m->surface:NULL,t);
    Correction fit=m?sectionFit(r,z,longHair):(Correction){0};
    float floorWeight=m&&m->neck?eased((.008f-z)/.011f):0,axis=0;
    if(floorWeight>0){
        axis=restPoint(r,0,z,longHair,t,d,fit).y;
        float support=clamp(r->face->chin.y*.001f-.005f,.055f,.069f);
        axis+=.81f*clamp(support-axis,0,.008f);
    }
    for(int i=0;i<=sides;i++){
        float a=((float)i/sides-.5f)*2*PI;
        a-=.50f*sine(a);
        float level=z;
        Vec rest;
        if(m&&m->neck&&z<.081f){
            // Open the bottom ring along the ramus toward the mastoid.
            // Preserve the frontal chin, lip split, and all upper rows.
            float c=cosine(a),h=clamp(f->lipZ*.001f-z,0,.08f);
            float arc=clamp((1-c)*.89f,0,1);
            float chin=.758f*arc*h*(.81f+.19f*h/(.003f+.001f*f->lipZ));
            // Raise the nape independently of the actor's lip height.
            // Reparameterize both lip rows identically behind the jaw.
            float mastoid=eased((.06f-c)*1.65f);
            float nape=(.081f-z)*(.48f-.19f*c)*(.77f+.23f*(.081f-z)/.084f);
            level+=chin+mastoid*(nape-chin);
        }
        if(level==z)rest=restPoint(r,a,z,longHair,t,d,fit);
        else{
            float q=(f->eyeZ-level*1000)/(f->eyeZ+3.f);
            Correction section=cosine(a)<-.45f?(Correction){0}:sectionFit(r,level,longHair);
            rest=restPoint(r,a,level,longHair,q,surfaceAdjustment(m->surface,q),section);
        }
        if(floorWeight>0&&absF(a)<1.25f)
            rest=chinFloor(rest,a,floorWeight,r->face->bone.breadth,axis);
        int eyePatch=m&&m->iris[rest.x>0].valid&&rest.y>.029f&&absF(z*1000-m->eye)<14;
        float center=m?m->eyeCenter:31*ratio(r->shape->eyes);
        ring[i].posed=expressPoint(&r->expression,r->face,rest,level,lower,f,center,eyePatch?1.f:opening);
        ring[i].posed=masseter(r->face,rest,ring[i].posed);
        if(m&&rest.y>.019f&&level>.003f&&level*1000<f->eyeZ+59){
            float x=rest.x*1000,h=level*1000;
            PadResponse skin=samplePad(m->pads,x,h);
            float free=eased((rest.y-.019f)*55)*skinFreedom(f,center,x,h);
            ring[i].posed=add(ring[i].posed,mul(skin.offset,.001f*free));
        }
        if(eyePatch)shapeEye(m,&ring[i].posed,z*1000-m->eye);
        ring[i].neutral=vec(rest.x*1000,rest.y*1000,level*1000);
    }
    if(m&&m->neck)ring[sides]=ring[0];
}
enum { CLOSE_SIDES=160 };
// Sample the fitted orbital rims and pupil independently of skin LOD.
// In particular, the close-up and the anatomy pass share the same pivot.
void placeGlobes(Rig *head,int longHair,float opening,int sides){
    Makeup *m=head->makeup;
    if(!m||sides<1||sides>CLOSE_SIDES)return;
    fitEyes(head,opening);
    for(int side=0;side<2;side++){
        Iris *eye=m->iris+side;
        if(!eye->valid)continue;
        float x=eye->x,z=m->eye+eye->z;
        Vec brow=landmark(head,longHair,x,z+13);
        Vec cheek=landmark(head,longHair,x,z-14);
        if(brow.y>29&&cheek.y>29)eye->rimY=.55f*brow.y+.45f*cheek.y;
        anchorEye(m,landmark(head,longHair,x-1,z),landmark(head,longHair,x+1,z));
    }
}
// The outer and deep surfaces collapse onto a common perimeter where
// thickness vanishes. No extra mesh is kept during a film render.
typedef struct {Vertex outer,inner;float depth;} PadSample;
static void showPad(Rig *r,FacePoint *ring,FacePoint *prev,FacePoint *next,int sides,BOOL connect){
    static PadSample prior[CLOSE_SIDES+1];
    PadSample left={0},corner={0};
    for(int i=0;i<=sides;i++){
        Vec q=ring[i].neutral;
        float depth=fatDepth(r->face->side+(q.x>0),q);
        float z=q.z-r->features->lipZ;
        float lateral=eased((absF(q.x)-r->features->mouth+1)/8);
        depth*=lateral+(1-lateral)*eased((absF(z)-2)/12);
        Vec u=sub(ring[i<sides?i+1:1].posed,ring[i?i-1:sides-1].posed);
        Vec v=sub(next[i].posed,prev[i].posed);
        Vec normal=unit(cross(v,u));
        Vec p=sub(ring[i].posed,mul(normal,.0016f));
        Vec deep=sub(p,mul(normal,.001f*depth));
        PadSample now={sample(r,p,normal,0,0),sample(r,deep,mul(normal,-1),0,0),depth};
        PadSample above=prior[i];
        float sum=now.depth+above.depth+corner.depth+left.depth;
        if(connect&&i&&sum>.001f){
            U32 tint=mixColor(0xb67030,0xffdf85,(int)clamp(sum*11,0,255));
            emit(r,corner.outer,above.outer,now.outer,tint,SOLID);
            emit(r,corner.outer,now.outer,left.outer,tint,SOLID);
            emit(r,corner.inner,now.inner,above.inner,tint,SOLID);
            emit(r,corner.inner,left.inner,now.inner,tint,SOLID);
        }
        corner=above;left=prior[i]=now;
    }
}
static void fittedMesh(Rig *r,int longHair,int detail,float opening,int layer){
    const Features *f=r->features;
    Makeup *m=r->makeup;
    // prepareHead has fitted the shared cranial frame.
    if(m)cheekLayers(r,longHair);
    if(m&&m->grainWeight>0&&layer<0){
        // Front UVs decrease along local X and Z. Keep both tangent
        // directions aligned with the actor through head tilt and nod.
        Vec tx=vec(m->grain.mirror?-1.f:1.f,0,0),tz=vec(0,0,1);
        if(r->nodCos){tx=headRotation(r,tx);tz=headRotation(r,tz);}
        tx=normalOf(r,tx);tz=normalOf(r,tz);
        Vec face=world(r,vec(0,.07f,.001f*f->eyeZ));
        Vec halfVector=unit(add(unit(sub(r->eye,face)),r->light));
        m->lightX=dot(tx,r->light);m->lightZ=dot(tz,r->light);
        m->halfX=dot(tx,halfVector);m->halfZ=dot(tz,halfVector);
        for(int i=0;i<2;i++){
            const Muscles *a=r->expression.muscle+i;
            m->crease[i]=mul(vec(clamp(a->frontalis,0,1),clamp(a->corrugator,0,1),
                clamp(a->orbital+.24f*a->zygomatic+.21f*(1-opening),0,1)),m->grainWeight);
        }
    }
    float l=f->lipZ*.001f,e=f->eyeZ*.001f;
    float aperture=clamp(f->lid*.00060f,.005f,.007f);
    float cuts[]={-.003f,l,l,e-aperture,e+aperture,.232f};
    // Spend the extra tessellation only where a pixel can resolve it.
    // The same fitted field and neutral UVs drive every level.
    BOOL close=detail==2&&r->projectedHead>=210;
    int sides=close?CLOSE_SIDES:detail==2?112:detail?56:32;
    int divisions[]={close?35:detail==2?24:9,1,close?56:detail==2?38:16,
        close?12:detail==2?8:4,close?50:detail==2?32:14};
    // Two sliding windows: estimate local tissue strain from the posed
    // samples, then compute normals from the corrected surface.
    static FacePoint raw[3][CLOSE_SIDES+1],rings[3][CLOSE_SIDES+1];
    static Vertex prior[CLOSE_SIDES+1];
    static Vec margin[2][CLOSE_SIDES+1];
    if(m)placeGlobes(r,longHair,opening,sides);
    int seam=divisions[0]+1,row=0;
    int bottom=seam+divisions[2],top=bottom+divisions[3];
    int rows=0;
    for(int b=0;b<COUNT(divisions);b++)rows+=divisions[b];
    for(int band=0;band<COUNT(divisions);band++){
        int steps=divisions[band];
        for(int j=band?1:0;j<=steps+2*(band==COUNT(divisions)-1);j++,row++){
            if(row<=rows){
                float z=cuts[band]+(cuts[band+1]-cuts[band])*j/steps;
                // Resolve the upper lid roll and crease without changing
                // the tessellation of the rest of the forehead.
                if(close&&band==4){
                    float rowIndex=j<=6?j/3.f:(float)(j-4);
                    z=cuts[4]+(cuts[5]-cuts[4])*rowIndex/(steps-4);
                }
                facialRing(r,raw[row%3],sides,z,longHair,opening,!band);
            }
            if(!row)continue;
            int k=row-1;
            if(k<=rows){
                FacePoint *lo=raw[(!k||k==seam?k:k-1)%3];
                FacePoint *hi=raw[(k==rows||k==seam-1?k:k+1)%3];
                conserveCheek(rings[k%3],raw[k%3],lo,hi,sides,f,&r->expression,r->face);
            }
            if(!k)continue;
            int n=k-1;
            FacePoint *ring=rings[n%3];
            if(n==seam&&layer<0)oralCavity(r,rings[(n+2)%3],ring,sides,close);
            FacePoint *prev=!n||n==seam?ring:rings[(n+2)%3];
            FacePoint *next=n==rows||n==seam-1?ring:rings[(n+1)%3];
            if(layer==CHEEK_FAT){
                showPad(r,ring,prev,next,sides,n&&n!=seam);
                continue;
            }
            Vertex left={0},corner={0};
            for(int i=0;i<=sides;i++){
                Vec du=sub(ring[i==sides?1:i+1].posed,ring[i?i-1:sides-1].posed);
                Vec dv=sub(next[i].posed,prev[i].posed);
                Vec uv=ring[i].neutral;
                Vec normal=cross(dv,du);
                // Broad support of the lower orbital fat pad. Use the
                // horizontal tangent of this deformed ring to estimate
                // the wider lighting footprint below the wet margin. Keep
                // the true normal at the rim, at the eye corners and
                // during strong contraction. Geometry and UVs do not move.
                if(layer<0&&uv.y>29&&uv.z<f->eyeZ-4&&uv.z>f->eyeZ-22){
                    float dy=f->eyeZ-uv.z;
                    float dx=absF(uv.x)-m->eyeCenter;
                    float pad=eased((dy-4)/4)*eased((22-dy)/8)*eased((21-absF(dx))/10);
                    float squeeze=m->crease[uv.x>0].z;
                    if(pad>0&&dot(normal,normal)>1.e-14f){
                        Vec broad=cross(vec(0,0,1),du);
                        if(dot(normal,broad)>0)
                            normal=mixV(unit(normal),unit(broad),pad*(.62f-.31f*squeeze));
                    }
                }
                Vec nrm;
                Vertex v=sampleSurface(r,ring[i].posed,normal,uv.x,uv.y,&nrm);
                if(!n&&layer<0&&m->neck&&i<sides)cervicalNormal(m,i,nrm,TRUE);
                if(layer<0&&uv.y>25&&v.light>0){
                    // The dry cheek has a broader, dimmer reflection than
                    // the T-zone. Follow the deformed normal and the camera.
                    Vec view=unit(sub(r->eye,v.p));
                    Vec halfVector=unit(add(view,r->light));
                    float h=clamp(dot(nrm,halfVector),0,1);
                    float fresnel=1-clamp(dot(view,halfVector),0,1);
                    float oil=.32f+.31f*contour(uv.x,uv.z-m->nose,18,37)
                        +.16f*contour(uv.x,uv.z-m->eye-35,43,26);
                    // Two areas of roughness, with bounded grazing gain.
                    float slope=1-h*h;
                    float lobe=.58f/sq(1+6*slope)+.42f/sq(1+27*slope);
                    v.sheen=eased((uv.y-25)/21)*oil*lobe*(1+7*sq(sq(fresnel)))*eased(v.light*4);
                    // Moist lip ridges use the same deformed surface normal.
                    float dz=uv.z-f->lipZ;
                    if(absF(dz)<11&&uv.y>32){
                        float height=clamp(.5f*f->lip,4.2f,8);
                        float rim=contour(uv.x,dz+(dz<0?.43f:-.29f)*height,f->mouth*.85f,height*.65f);
                        float wet=dz<0?.72f:.47f;
                        v.sheen+=wet*rim*eased(v.light*4)*(.28f/sq(1+4*slope)+.72f/sq(1+36*slope));
                    }
                }
                if(layer<0)v.bounce=uv.z;
                if(layer<0&&close&&(n==top||n==bottom))margin[n==top][i]=ring[i].posed;
                if(i&&n&&n!=seam){
                    int mat=n>bottom&&n<=top?CORNEA_MAP:FACE_MAP;
                    U32 tint=0;
                    BOOL lid=FALSE;
                    if(layer==FACE_SKIN){
                        if(mat==CORNEA_MAP&&uv.y>29){
                            float x=absF(.5f*(ring[i-1].neutral.x+uv.x));
                            float centre=m?m->eyeCenter:31*ratio(r->shape->eyes);
                            float t=(n-bottom-.5f)/(top-bottom);
                            lid=sq((x-centre)/13.7f)+sq(2*t-1)<1;
                        }
                        mat=SOLID;tint=0xd49e80;
                    }
                    if(!lid){
                        emit(r,corner,prior[i],v,tint,mat);
                        emit(r,corner,v,left,tint,mat);
                    }
                }
                if(n)corner=prior[i];
                prior[i]=v;left=v;
            }
            if(!n&&layer<0&&m->neck)joinCervical(r,prior,sides);
        }
    }
    // Blend the subpixel strands over the completed eyelids. Submitting
    // them during the row scan would leave the sky behind the upper lid.
    if(layer<0&&close)for(int k=0;k<2;k++)for(int i=1;i<=sides;i++){
        if(margin[k][i].y>.029f)lidLashes(r,margin[k][i-1],margin[k][i],k,i);
    }
}
void studySurface(Rig *rig,const Anatomy *body,int layer){
    studyHead(rig);
    rig->projectedHead=360;
    fittedMesh(rig,body->hair,2,body->opening,layer);
}
// The eyelids meet along the same curved surface. Iris coordinates are in
// metres relative to the pupil, so the upper lid can occlude it mid-blink.
static void strip(Rig *r,Vertex previous[2],int j,Vertex a,Vertex b,U32 color,int material){
    if(j){
        emit(r,previous[0],previous[1],b,color,material);
        emit(r,previous[0],b,a,color,material);
    }
    previous[0]=a;previous[1]=b;
}
static void eyeMesh(Rig *r,float k,int longHair,U32 skin,U32 hair,float opening){
    int steps=r->detail>1?20:9;
    Vertex eye[2],brow[2],upper[2],lower[2],lash[2];
    const Features *f=r->features;
    float center=.0305f*ratio(r->shape->eyes),level=f->eyeZ*.001f;
    Vec previous={0};
    for(int j=0;j<=steps;j++){
        float t=2.f*j/steps-1,arc=1-t*t;
        float x=k*(center+.0147f*t);
        float height=level+.00105f*t;
        float low=height-.00040f*f->lid*arc;
        float high=low+opening*.00088f*f->lid*arc*(1-.12f*t);
        Vec a=onFace(r,x,high,.0008f+.0034f*arc,longHair);
        Vec b=onFace(r,x,low,.0008f+.0034f*arc,longHair);
        Vec n=vec(k*(.32f+t*.65f),1,0);
        Vertex top=sample(r,a,n,x-k*center,high-level-.00075f);
        Vertex bottom=sample(r,b,n,x-k*center,low-level-.00075f);
        strip(r,eye,j,top,bottom,0,EYE);
        Vec fold=onFace(r,x,high+.0043f*arc,.0006f+.001f*arc,longHair);
        Vec rim=onFace(r,x,high+.0011f*arc,.001f+.0036f*arc,longHair);
        Vec bag=onFace(r,x,low-.0034f*arc,.0007f,longHair);
        Vertex edge=sample(r,rim,n,t,0),crease=sample(r,fold,add(n,vec(0,0,-.32f)),t,1);
        U32 lineColor=mixColor(skin,0x452019,88)|SKIN;
        strip(r,lash,j,top,edge,mixColor(hair,0x1d120f,149),SOLID);
        strip(r,upper,j,edge,crease,mixColor(skin,0x734339,95)|SKIN,SOLID);
        strip(r,lower,j,bottom,sample(r,bag,add(n,vec(0,0,.24f)),t,1),mixColor(skin,0x944d43,64)|SKIN,SOLID);
        if(j&&r->detail>1)line(r,previous,fold,.00033f,lineColor);
        previous=fold;
        float bx=k*(.033f*ratio(r->shape->eyes)+.021f*t);
        float bz=level+f->brow*.001f+.003f*arc+.0013f*t-.002f;
        float span=(.0003f+.0017f*arc)*(1-.40f*t);
        Vertex left=sample(r,onFace(r,bx,bz+span,.0011f,longHair),n,t*.4f,0);
        Vertex right=sample(r,onFace(r,bx,bz-span,.0011f,longHair),n,t*.4f,.01f);
        U32 tint=mixColor(hair,skin,65+(int)(134*t*t))|SKIN;
        strip(r,brow,j,left,right,tint,HAIR_FIBER);
        if(r->detail==2&&j&&j<steps){
            Vec tip=onFace(r,bx+k*.0026f,bz+span+.0004f*sine(17*t),.0015f,longHair);
            Vec start=onFace(r,bx,bz-span,.00145f,longHair);
            line(r,start,tip,.00021f,mixColor(tint,hair,75));
        }
    }
}
static void lips(Rig *r,int longHair){
    const Features *f=r->features;
    Vertex upper[2],lower[2],gap[2];
    Vec last={0};
    U32 tint=(longHair?0xb15c55:0xb97760)|SKIN;
    if(r->shape->skin)tint=mixColor(r->shape->skin,0x8d2735,125)|SKIN;
    for(int i=0;i<=26;i++){
        float t=i/13.f-1,arc=1-t*t;
        float x=t*f->mouth*.001f,z=f->lipZ*.001f+.0017f*t*t-.00042f*cosine(t*PI*2);
        float top=z+f->lip*.00047f*arc+.00185f*mound(absF(t)-.26f,0,.31f,1);
        float drop=r->speech*.008f*arc;
        float low=z-f->lip*.00061f*arc-drop;
        Vec m=onFace(r,x,z,.0008f+.0027f*arc,longHair);
        Vec a=onFace(r,x,top,.0011f,longHair);
        Vec edge=onFace(r,x,z-drop,.0008f+.0027f*arc,longHair);
        Vec b=onFace(r,x,low,.001f,longHair);
        Vec n=vec(t*.6f,1,0);
        Vertex mid=sample(r,m,add(n,vec(0,0,-.3f)),t,0);
        Vertex rim=sample(r,edge,add(n,vec(0,0,.22f)),t,0);
        strip(r,upper,i,sample(r,a,n,t,.01f),mid,tint,PORE);
        strip(r,gap,i,mid,rim,0x431f26,SOLID);
        strip(r,lower,i,rim,sample(r,b,add(n,vec(0,0,-.4f)),t,.01f),mixColor(tint,0xf4ae93,39)|SKIN,PORE);
        if(i)line(r,last,m,.00051f,0x6c3831);
        last=m;
    }
}
// The hairline, parted crown and locks share the same root surface.
static Vec crown(Rig *r,float a,float t,int longHair,Vec *normal){
    float front=cosine(a),side=sine(a);
    float border=.86f*front-.435f+.029f*side+.027f*sine(4*a);
    border+=.055f*clamp(2*front,0,1)-.084f*mound(side+.28f,front-1,.22f,.32f);
    // Lift the hair at the temples to pass behind the ear. The longer
    // section sweeps over the part and down the far side of the face.
    float tuck=mound(0,front-.03f,1,.66f);
    float parted=mound(side+.225f,front-1,.47f,.5f);
    border=border*(1-tuck)+.118f*tuck;
    if(longHair)border+=.086f*parted-.074f*mound(side-.52f,front-.90f,.41f,.37f);
    float lat=border+(PI*.5f-border)*t;
    a+=sine(PI*t)*((longHair?-.38f:.24f)+.041f*sine(5*a));
    if(longHair)lat+=.014f*sine(25*a)*sq(1-t);
    float sn=sine(a),cs=cosine(a),c=cosine(lat),s=sine(lat);
    float sweep=sine(21*a-4*lat);
    float wave=(.0016f*sweep+.002f*sine(5*a+2*lat))*c;
    float quiff=(longHair?.004f:.011f)*clamp(front,0,1)*sine(PI*t);
    *normal=vec(sn*c+.09f*sweep*cs,cs*c-.09f*sweep*sn,s);
    float z=.122f+s*(.122f+wave+quiff);
    // Follow the same cranium profile at the temples and above the ears.
    Section skull=headSection(r,z,longHair);
    float x=(.081f+wave)*c,y=(.109f+wave+quiff)*c;
    if(z<.231f){
        if(x<skull.width+.005f)x=skull.width+.005f;
        if(y<skull.depth+.005f)y=skull.depth+.005f;
    }
    return vec(x*sn+.002f*s,y*cs+(z>.06f?-.017f:skull.front),z);
}
static Vec cubic(Vec a,Vec b,Vec c,Vec d,float t){
    float u=1-t;
    return add(add(mul(a,u*u*u),mul(b,3*u*u*t)),add(mul(c,3*u*t*t),mul(d,t*t*t)));
}
// Locks fan out from one part, follow the temples, then fall in front
// of the collar on one side and behind the ear on the other.
static void partedHair(Rig *r,U32 hair,int detail){
    U32 seed=90872;
    for(int side=0;side<2;side++){
        int count=detail==2?34:16,steps=detail==2?24:12;
        Vertex cover[25];
        float k=side?-1.f:1.f;
        for(int j=0;j<count;j++){
            float u=(float)j/(count-1),wave=random01(&seed)*2-1;
            float thick=(j%4==0?.00059f:.0038f)*(.78f+.42f*random01(&seed));
            if(detail<2)thick=.007f;
            float offset=.0014f*wave;
            Vec part=vec(-.014f+.002f*k,.074f-u*.11f,.196f+.048f*sine(2.07f*u)+offset);
            Vec crest=vec(k*(.037f+.012f*u),.075f-u*.093f,.218f+.019f*u+offset);
            Vec turnPoint=vec(k*(.070f+.007f*u),.065f-u*.068f,.184f+.022f*u+offset);
            Vec temple=vec(k*(.071f+.013f*u+offset),.052f-u*.058f,.124f+.037f*u);
            if(side){
                crest.x*=.85f;crest.z-=.012f;
                temple.x*=.93f;
                temple.y-=.026f;temple.z+=.020f;
            }
            Vec middle=vec(k*(.064f+.027f*u+offset),.047f-.084f*u,.088f+.014f*u);
            Vec drape=vec(k*(.079f+.020f*u),.044f-.074f*u,.003f);
            Vec end=vec(k*(.069f+.025f*u+.004f*wave),.066f-.095f*u,-.061f-.019f*wave);
            if(side){
                middle.y=-.056f-.023f*u;middle.x*=1.014f;
                drape.y-=.041f;end.y-=.043f;
            }else{
                temple.y=.030f-.060f*u;temple.z+=.031f;
                middle.y=-.040f-.032f*u;middle.x*=1.04f;middle.z+=.043f;
                drape.y=-.027f-.040f*u;end.y=.036f-.094f*u;
            }
            U32 shade=mixColor(hair,0x966546,(int)(7+random01(&seed)*(j%4==0?68:32)));
            Vertex pair[2],last={0},corner={0};
            for(int j2=0;j2<=steps;j2++){
                float t=(float)j2/steps,b=clamp((t-.43f)/.57f,0,1);
                Vec p=t<.43f?cubic(part,crest,turnPoint,temple,t/.43f):cubic(temple,middle,drape,end,b);
                p.x+=.0026f*k*sine(14*t+u*5+wave)*sine(t*PI);
                float h=clamp(2*t,0,1);
                Vec normal=unit(vec(k*(.2f+.6f*h),1-.48f*h-.52f*u,.76f-h));
                Vertex q=sample(r,sub(p,mul(normal,.0012f)),normal,u,t*.6f);
                if(j&&j2){
                    emit(r,last,corner,cover[j2],hair,HAIR_FIBER);
                    emit(r,last,cover[j2],q,hair,HAIR_FIBER);
                }
                if(j)corner=cover[j2];
                last=cover[j2]=q;
                Vec lateral=unit(vec(-.23f*k,sine(PI*t*.64f),1-clamp(3*t,0,1)));
                Vec d=mul(lateral,thick*clamp(t*11,.04f,1)*clamp((1-t)*5,.03f,1));
                strip(r,pair,j2,sample(r,sub(p,d),normal,u,t*.6f),sample(r,add(p,d),normal,u+.035f,t*.6f),shade,HAIR_FIBER);
            }
        }
    }
}
static Vertex hairVertex(Rig *r,Vec p,Vec n){
    Vertex v=sample(r,p,n,p.x*1000,p.y*1000);
    v.bounce=p.z*1000;
    return v;
}
// Sample the 256-square original analysis map, not the projected texture.
// A focal-length change or eviction must not change the haircut.
enum { GUIDE_ROWS=9, GUIDE_COLS=17 };
typedef struct {Vec displacement[3][GUIDE_COLS][GUIDE_ROWS];} HairSupport;
typedef struct {
    float line[25],lateral[2][17],height,part,drop,sign;
    float fullness[2][7];
    int shortCut;
    U32 identity;
    Rig *rig;
    const struct CollarField *drape;
    const HairSupport *settled;
    float separate[2][4][9];
} HairShape;
static int strandLuma(U32 q){return (int)(((q>>16)*3+((q>>8)&255)*6+(q&255))/10);}
static int hairTone(const Makeup *m,int x,int y){
    return strandLuma(m->hairGuide[256*limit(y,0,255)+limit(m->map->mirror?255-x:x,0,255)]);
}
// A dark patch beside the cheek in front view can be hair behind the
// ear. Look for a cheek-coloured helix with dark hair directly behind it
// in the calibrated side crop. Always use the analysis resolution.
static float exposedEar(const Projection *side,const U32 *photo){
    if(!photo||side->scale<=0)return 0;
    int votes=0;
    for(int row=0;row<7;row++){
        int y=(int)(side->v+(4+5*row)*side->scale);
        if((U32)y>=PHOTO_SIDE)continue;
        const U32 *line=photo+y*PHOTO_SIDE;
        int rear=(int)(side->u-60*side->scale),cheek=(int)(side->u+36*side->scale);
        if(rear<0||cheek>=PHOTO_SIDE)continue;
        int dark=strandLuma(line[side->mirror?255-rear:rear]);
        U32 skin=line[side->mirror?255-cheek:cheek];
        int soft=strandLuma(skin);
        if(soft-dark<36)continue;
        for(int j=0;j<6;j++){
            int x=(int)(side->u-(16+4*j)*side->scale);
            U32 q=line[side->mirror?255-x:x];
            int tone=strandLuma(q);
            int tint=(int)(q>>16)-(int)(q&255)-(int)(skin>>16)+(int)(skin&255);
            if(tone>dark+(soft-dark)*.5f&&tone<soft+48&&tint>-38&&tint<46)votes++;
        }
    }
    return eased((votes-12)/17.f);
}
// Measure the outer edge independently on either side, below the crown.
// Require a persistent dark run with a lighter background just outside.
// A clipped portrait, dark backdrop or garment is not evidence of volume.
static float lockWidth(const Makeup *m,float px,int side,int row,int threshold){
    const Projection *a=m->map;
    float z=130.f-30*row,sum=0;
    int count=0;
    float sign=side?1.f:-1.f;
    for(int r=-2;r<=2;r++){
        int y=(int)(a->v+(m->eye-z+4*r)*a->scale);
        if(y<1||y>254)continue;
        int run=0;
        for(int j=(int)(px*143);j>px*72;j--){
            int x=(int)(a->u-sign*j);
            if(x<9||x>246)continue;
            run=hairTone(m,x,y)<threshold?run+1:0;
            if(run!=4)continue;
            int outer=hairTone(m,x-(int)sign*7,y);
            int inner=hairTone(m,x,y);
            if(outer>threshold&&outer>inner+26){
                sum+=(j+3)/px;
                count++;
            }
            break;
        }
    }
    if(count<3)return 0;
    float expected=87+row*3.3f;
    return .001f*clamp((sum/count-expected)*.84f,-4,19);
}
static void measureHair(HairShape *h,const Makeup *m){
    memset(h->fullness,0,sizeof h->fullness);
    h->identity=(U32)m->frontId^(U32)(m->frontId>>32);
    const Projection *a=m->map;
    float px=clamp(m->span*1.06f,.27f,1.25f);
    int skin=strandLuma(m->skin),hair=strandLuma(m->hair);
    int threshold=hair+limit((skin-hair)*4/10,22,62);
    BOOL dark=m->hairGuide&&skin-hair>45;
    h->shortCut=m->cropped;
    h->sign=m->sweep;
    h->drop=0;
    h->part=m->cropped?0:-.017f*h->sign;
    h->height=m->cropped?.245f:.248f;
    int top=256,ok=0;
    float defaults[25];
    for(int i=0;i<25;i++){
        float x=(i-12)*5.f,offset=x*h->sign;
        float z=(m->cropped?181:185)-.006f*x*x-(m->cropped?0:.15f*offset);
        defaults[i]=h->line[i]=z*.001f;
        if(!dark)continue;
        int col=(int)(a->u-x*px),run=0;
        if(col<3||col>252)continue;
        for(int y=1;y<a->v-16*a->scale;y++){
            if(hairTone(m,col,y)<threshold)run++;else run=0;
            if(run==5){top=minI(top,y-4);break;}
        }
        // Work up from the forehead, above even a thick eyebrow.
        int start=(int)(a->v-30*a->scale);
        run=0;
        for(int y=start;y>=2;y--){
            int c=hairTone(m,col-1,y)+hairTone(m,col,y)+hairTone(m,col+1,y);
            run=c<3*threshold?run+1:0;
            if(run<3)continue;
            // The first opaque row lies above the roots. Follow the
            // transition into skin at the scale of the analysis image.
            float height=m->eye+(a->v-y-2.5f)/a->scale;
            float rootBand=clamp(2.f/a->scale,1.6f,4.f);
            height-=rootBand*(h->shortCut?.76f:1.1f);
            if(height<219){
                h->line[i]=.001f*clamp(height,z-24,z+24);
                ok++;
            }
            break;
        }
    }
    if(ok<9){dark=FALSE;memcpy(h->line,defaults,sizeof defaults);}
    for(int blur=0;blur<2;blur++){
        float last=h->line[0];
        for(int i=1;i<24;i++){
            float v=h->line[i];
            h->line[i]=.25f*(last+2*v+h->line[i+1]);
            last=v;
        }
    }
    if(dark&&top>1&&top<62){
        float observed=.001f*(m->eye+(a->v-top)/a->scale);
        h->height=clamp(observed,.245f,.256f);
    }
    if(dark&&!m->cropped){
        int high=7;
        for(int i=8;i<=17;i++)if(h->line[i]>h->line[high])high=i;
        h->part=(high-12)*.005f;
    }
    for(int side=0;side<2;side++){
        float k=side?1.f:-1.f;
        for(int i=0;i<=16;i++){
            float z=.10f+(h->height-.1f)*i/16;
            float w=(m->cropped?.079f:.086f)*root(clamp(1-sq((z-.129f)/(h->height-.129f)),0,1));
            h->lateral[side][i]=w;
            if(!dark||i==16)continue;
            int y=(int)(a->v+(m->eye-z*1000)*a->scale);
            if(y<1||y>252)continue;
            int run=0;
            for(int j=(int)(px*121);j>5;j--){
                int x=(int)(a->u-k*j);
                if(x<1||x>254)continue;
                run=hairTone(m,x,y)<threshold?run+1:0;
                if(run==4){
                    float width=.001f*(j+3)/px;
                    h->lateral[side][i]=clamp(width,w-.009f,w+.016f);
                    break;
                }
            }
        }
    }
    if(dark&&!m->cropped){
        int coverage=0;
        for(int side=0;side<2;side++){
            float observed[7];
            for(int row=0;row<7;row++)observed[row]=lockWidth(m,px,side,row,threshold);
            for(int row=0;row<7;row++)
                h->fullness[side][row]=.25f*(observed[maxI(0,row-1)]+
                    2*observed[row]+observed[minI(6,row+1)]);
        }
        for(int i=0;i<10;i++){
            int x=(int)(a->u-h->sign*(57+2*i)*px);
            int y=(int)(a->v+12*a->scale);
            if(hairTone(m,x,y)<threshold)coverage++;
        }
        h->drop=eased((coverage-2)*.16f);
        const Projection *side=&m->map[SIDE_REF];
        if(h->drop>0&&side->pixels&&m->source&&h->sign==(side->mirror?-1.f:1.f))
            h->drop*=1-exposedEar(side,getPhoto(m->source->side));
    }
}
// Blend two neighbouring silhouette measurements across a vertical section.
static float strandCurve(const float *line,int last,float u){
    u=clamp(u,0,last-.0001f);
    int j=(int)u;
    float a=line[j],b=line[j+1],t=u-j;
    return a+(b-a)*t+.20f*((line[maxI(0,j-1)]-2*a+b)*(1-t)+(a-2*b+line[minI(last,j+2)])*t);
}
static Vec hairCap(const HairShape *h,float a,float t,Vec *normal){
    float sn=sine(a),cs=cosine(a);
    float front=strandCurve(h->line,24,12+14*sn);
    float edge=.041f+.092f*eased((cs+.92f)/.78f);
    edge+=(front-edge)*eased((cs-.11f)/.52f);
    // A heavy sweep also covers the gap between the top of the
    // sideburn and the outermost reliable hairline measurement.
    edge-=.0065f*h->drop*mound(a-h->sign*1.07f,0,.38f,1);
    // Seat the side of the cap against the upper helix. The frontal
    // photograph does not observe the hair roots directly over the ear.
    edge-=.0118f*mound(cs+.01f,0,.36f,1);
    if(h->shortCut){
        edge-=.014f*mound(0,cs-.30f,1,.22f);
        edge+=.021f*eased(-cs);
        // Follow the rim behind the ear instead of ending the crown
        // high above a solid patch of dark scalp.
        edge-=.014f*mound(0,cs+.50f,1,.41f);
    }
    edge+=.0012f*sine(17*a)+.0007f*sine(29*a);
    float z=edge+(h->height-edge)*sine(clamp(t,0,1)*PI*.5f);
    float lat=(z-.119f)/(h->height-.119f),c=root(clamp(1-lat*lat,0,1));
    float measured=strandCurve(h->lateral[sn>0],16,16*(z-.1f)/(h->height-.1f));
    float wave=.0014f*sine(9*a+4*t)+.0008f*sine(26*a+12*t)+.0007f*sine(57*a-6*t);
    float lift=mound(0,z-.194f,1,.064f);
    float x=(.081f+wave)*c+.007f*lift;
    x+=.51f*(measured-x);
    if(h->shortCut)x+=.003f*lift;
    else x+=(.005f+.003f*h->drop*sn*h->sign)*c;
    x=clamp(x,(.078f+.005f*lift)*c,.108f*c);
    float y=(.109f+wave)*c+.010f*lift;
    if(h->shortCut){
        float nape=eased((.136f-z)/.088f)*eased(-cs);
        y-=.022f*nape;
        // Taper the last few rows into the scalp instead of leaving a
        // horizontal shelf at the nape or above the forehead.
        float end=1-eased(t*4.5f);
        y-=end*(.010f*nape+.008f*eased(cs));
        x-=end*.005f;
        z+=.0035f*end*sine(7*a);
    }
    // Tuck the root against the scalp. Start the growth parallel to
    // the forehead before bending outward into the swept crown.
    float rootInset=(h->shortCut?.007f:.004f)*(1-eased(t*5))*eased(cs+.22f);
    y-=rootInset*.94f;
    x-=rootInset*.1f;
    float u=clamp(t,0,1);
    z+=(wave*1.8f+.001f*sine(15*a))*c*eased(u*5);
    if(!h->shortCut){
        // A shallow part separates the two arcs of the crown.
        float part=sn*x+.004f*h->sign*u-h->part;
        float valley=mound(part,0,.008f,1)*eased(.48f+cs*c);
        z-=.005f*valley;
        y-=.003f*c*valley;
        float tuck=(1-eased(t*4))*eased(cs*1.8f);
        y-=.011f*tuck;
        x-=.007f*tuck;
    }
    Vec p=vec(sn*x+.004f*h->sign*u,y*cs-.018f,z);
    float base=eased(u*(h->shortCut?3.8f:6.5f));
    if(base<1){
        Vec scalp=headPoint(h->rig,a,z,!h->shortCut);
        float raise=t<0?-.003f:.00045f+.0035f*eased(u*9);
        scalp=add(scalp,vec(sn*raise,cs*raise,0));
        p=add(scalp,mul(sub(p,scalp),base));
    }
    *normal=vec(sn*c,cs*c,lat);
    return p;
}
static Vec fallPoint(const HairShape *h,float u,float t,Vec *normal){
    float a=1.84f+u*(2*PI-3.68f),front=cosine(u*PI);
    float turn=.078f*eased(t/.28f)-.50f*eased((t-.34f)/.45f);
    a+=front*turn+.039f*sine(8*t+u*13)+.029f*sine(6*t+u*31);
    float wave=.0024f*sine(13*t+23*u)+.0014f*sine(97*u-5*t);
    float end=.095f+.003f*front+.008f*sine(22*u)+.005f*sine(49*u)+.002f*sine(91*u);
    float z=.164f-(.164f+end)*t-.0065f*sq(front)*eased((t-.66f)*2.94f);
    float w=.085f+.007f*sine(6*t)+.014f*t+.018f*t*t*t+wave;
    w+=.003f*front*eased(t*4)*sine(PI*t);
    float d=.098f+.009f*sine(PI*t)+.004f*t*t+wave;
    float sn=sine(a),cs=cosine(a);
    float fullness=strandCurve(h->fullness[sn>0],6,(.130f-z)/.030f);
    float lower=eased((.157f-z)/.059f);
    // The rear layers have room to loft away from the head, then turn
    // forward below the ear. Fade the left/right fit at the centre back.
    float hem=eased((.042f-z)/.112f);
    w+=lower*sn*sn*(fullness*(1-.88f*hem)+.003f-.007f*hem);
    w+=eased((.164f-z)/.082f)*(1-.79f*hem)*sq(front)*(.0022f+.0036f*sn*h->sign);
    d+=lower*(.006f+.29f*fullness*sn*sn);
    float curl=eased((.066f-z)/.081f)*sq(front);
    float forward=curl*(.011f+.006f*sine(16*u+5*t));
    w+=curl*(.003f*sine(14*u+7*t)-.002f);
    *normal=unit(vec(sn,cs+.2f*curl,.21f-.36f*t));
    return vec(w*sn,d*cs-.019f+forward,z);
}
// The lock at the more covered temple follows the subject's part. A
// broad front lock stays clear of the ear; rear strands pass behind it.
static Vec sweepPoint(const HairShape *h,float u,float t,Vec *normal){
    float k=h->sign,wave=sine(24*u),drop=h->drop;
    Vec start=vec(h->part,.062f-.054f*u,.191f+.044f*u);
    Vec ridge=vec(.034f*k,.081f-.050f*u,.219f+.027f*u);
    Vec bend=vec(.069f*k,.076f-.056f*u,.163f+.053f*u);
    Vec temple=vec(k*(.065f+.018f*u),.033f-.089f*u,.138f+.018f*u);
    Vec fold=vec(k*(.070f+.028f*u),-.040f-.04f*u,.091f);
    Vec curl=vec(k*(.071f+.019f*u),-.021f-.054f*u,-.020f);
    Vec tip=vec(k*(.064f+.034f*u+.004f*wave),.023f-.070f*u,
        -.080f+.011f*u+.006f*wave+.003f*cosine(39*u));
    Vec p=t<.41f?cubic(start,ridge,bend,temple,t/.41f):
        cubic(temple,fold,curl,tip,(t-.41f)/.59f);
    float drape=eased((.18f-p.z)/.045f);
    float tuck=eased((.141f-p.z)/.021f)*eased((p.z-.060f)/.017f);
    // Carry the main sweep over the temple and behind the ear.
    float lower=eased((.170f-p.z)/.099f);
    float width=sine(u*PI*.78f),roll=eased((u-.58f)*2.8f);
    float y=.043f-.037f*u-.006f*roll+.003f*sine(11*t+u*2);
    float x=.059f+.031f*width-.010f*roll+.002f*sine(13*t+8*u);
    float ends=eased((.028f-p.z)/.097f);
    x+=lower*(.004f*width-.003f+.002f*wave)+ends*(.019f*u+.005f*wave);
    y-=lower*(.085f-.006f*u)+ends*(-.058f+.021f*u+.004f*sine(11*t+u*15));
    x+=tuck*.004f*eased((.124f-p.z)/.021f);
    p.y+=tuck*clamp(-.045f-p.y,-.08f,0);
    p.x+=drop*drape*(k*x-p.x);
    p.y+=drop*drape*(y-p.y);
    // Feather the leading edge into the temple before it turns back
    // over the ear. Leave the outer volume of the sweep undisturbed.
    float feather=mound(t-.405f,u,.174f,.29f)*(1-.65f*drop);
    p.x-=k*.0032f*feather;
    p.y-=.0064f*feather;
    p.z+=.0026f*feather;
    p.z+=drop*ends*(.006f*sine(15*u+1.1f)+.003f*sine(64*u));
    p.x+=k*(.0020f*sine(13*t+3*u)+.0006f*sine(10*t+56*u))*sine(t*PI);
    *normal=unit(vec(k*(.35f+u*.71f),1-.93f*u,.47f-.66f*t));
    return p;
}
static Vec guidePoint(const HairShape *h,int section,float u,float t,Vec *n){
    if(section==3){
        // Comb separate locks from the temple. Adjacent locks follow
        // slightly different curves around the ear, then flare at the tips.
        float strand=sine(16*u+1.2f),turn=eased(t*2.15f),tip=eased((t-.55f)*2.22f);
        float z=.182f-t*(.256f+.008f*sine(11*u)+.003f*sine(22*u)+.009f);
        float blend=eased(t*5);
        float x=.048f+.019f*u+.003f*sine(10*t+1.7f*u)+.009f*turn;
        x+=(.008f+.016f*u)*blend;
        x+=.002f*strand*turn+.003f*sine(15*t+4*u)*tip;
        float y=.008f+.039f*(1-eased(t*3))-.010f*u+.002f*sine(13*t+5*u);
        y+=.003f*strand-.036f*eased((t-.35f+.14f*u)*3.7f)+(.050f-.049f*u)*tip;
        y-=.003f*(1-blend);
        x+=.005f*(1-blend);
        y+=.006f*mound(t-.21f,0,.16f,1);
        // Inner wisps pass the temple, outer locks pass over the ear
        // and join the back before their ends turn over the shoulder.
        float around=eased((t-.08f)*5)*eased((.78f-t)*3);
        float back=eased((u-.09f)*1.4f);
        y-=around*back*(.046f-.028f*turn);
        x+=around*.002f*eased((u-.22f)*5);
        float ear=eased((.143f-z)/.028f)*eased((z-.045f)/.022f);
        x+=ear*.005f*eased((u-.12f)*5);
        x+=tip*(.007f*u-.007f+.004f*strand);
        *n=unit(vec(h->sign*(.19f+u*.60f),1,.33f-.43f*t));
        return vec(x*h->sign,y,z);
    }
    if(section==2)return sweepPoint(h,u,t,n);
    if(section==1)return fallPoint(h,u,t,n);
    return hairCap(h,(u-.5f)*2*PI,t,n);
}
// Unwrap the already posed neck, roll and jacket about the collar.
// In a radial section, r-z increases going down the neck and out along
// the shoulder. The greatest r+z at that station is the visible support.
// Keep one 4 KiB scratch for the current actor, independent of the camera.
enum { DRAPE=32 };
typedef struct CollarField {float height[DRAPE][DRAPE];} CollarField;
static float aroundNeck(float x,float y){
    float u=y/clamp(absF(x)+absF(y),.00001f,1);
    return (x<0?2-u:u<0?4+u:u)*(.25f*DRAPE);
}
static Vec collarChart(Vec q){
    float radius=root(q.x*q.x+q.y*q.y);
    return vec(aroundNeck(q.x,q.y),(radius-q.z)*100,radius+q.z);
}
static void coverCollar(CollarField *cloth,Vec a,Vec b,Vec c){
    Vec o=collarChart(a),u=sub(collarChart(b),o),v=sub(collarChart(c),o);
    // Continue through the cut on the +X axis. Very wide projections
    // cross the centre of the neck, outside this contact chart.
    if(absF(u.x)>DRAPE*.5f)u.x+=u.x>0?-DRAPE:DRAPE;
    if(absF(v.x)>DRAPE*.5f)v.x+=v.x>0?-DRAPE:DRAPE;
    if(absF(u.x)>8||absF(v.x)>8)return;
    float det=u.x*v.y-u.y*v.x;
    if(absF(det)<.00001f)return;
    int lo=(int)(o.x+DRAPE)+minI(0,minI((int)u.x,(int)v.x))-1;
    int hi=(int)(o.x+DRAPE)+maxI(0,maxI((int)u.x,(int)v.x))+1;
    int start=maxI(0,(int)o.y+minI(0,minI((int)u.y,(int)v.y))-2);
    int end=minI(DRAPE-1,(int)o.y+maxI(0,maxI((int)u.y,(int)v.y))+2);
    for(int j=start;j<=end;j++)for(int i=lo;i<=hi;i++){
        float dx=i-DRAPE-o.x,dy=j-o.y;
        float f=(dx*v.y-dy*v.x)/det,g=(dy*u.x-dx*u.y)/det;
        if(f<-.00001f||g<-.00001f||f+g>1.00001f)continue;
        float high=o.z+u.z*f+v.z*g;
        float *cell=&cloth->height[j][i&(DRAPE-1)];
        if(high>*cell)*cell=high;
    }
}
static const CollarField *captureDrape(const Rig *r){
    static CollarField cloth;
    if(!r->mesh||!r->collarWidth||r->basis)return NULL;
    for(int j=0;j<DRAPE;j++)for(int i=0;i<DRAPE;i++)cloth.height[j][i]=-1;
    float sn=sine(r->collarYaw),cs=cosine(r->collarYaw);
    float sx=(r->shape->face?r->shape->face*.01f:.97f)/r->scale.x;
    float sy=(r->shape->face?1.f:.96f)/r->scale.y;
    float inv=1/(r->cs*r->cs+r->sn*r->sn);
    Vec x=mul(vec(r->cs,r->sn,0),sx*inv),y=mul(vec(-r->sn,r->cs,0),sy*inv);
    Vec right=sub(mul(x,cs),mul(y,sn)),front=add(mul(x,sn),mul(y,cs));
    front.z=-r->collarLean/r->scale.z;
    for(int i=0;i<r->mesh->count;i++){
        const Facet *f=r->mesh->faces+i;
        if(f->material!=RIB&&f->material!=CLOTH&&f->material!=NECK_MAP&&f->material!=JUNCTION_MAP)continue;
        Vec p[3]={f->a.p,f->b.p,f->c.p};
        int j;
        for(j=0;j<3;j++){
            Vec d=sub(p[j],r->origin);
            float z=d.z/r->scale.z;
            if(z<-.20f||z>.085f)break;
            p[j]=vec(dot(d,right),dot(d,front)+.032f,z);
            if(sq(p[j].x)+sq(p[j].y)>sq(.22f))break;
        }
        if(j==3)coverCollar(&cloth,p[0],p[1],p[2]);
    }
    return &cloth;
}
// Resolve along the profile normal. A vertical collar moves a strand
// radially, a flat shoulder lifts it, and the intervening fold does both.
static Vec drapeOffset(const CollarField *cloth,Vec q){
    Vec zero={0};
    if(!cloth)return zero;
    Vec p=collarChart(q);
    if(p.y<0||p.y>=DRAPE-1)return zero;
    int i=(int)p.x,j=(int)p.y,lo=i&(DRAPE-1),hi=(i+1)&(DRAPE-1);
    const float *a=cloth->height[j],*b=cloth->height[j+1];
    if(a[lo]<-.5f||a[hi]<-.5f||b[lo]<-.5f||b[hi]<-.5f)return zero;
    float h=a[lo]+(p.x-i)*(a[hi]-a[lo]),k=b[lo]+(p.x-i)*(b[hi]-b[lo]);
    float depth=h+(k-h)*(p.y-j)+.0014f-p.z;
    if(depth<=0)return zero;
    // Centre the derivative on each row and interpolate it to avoid a
    // change in contact direction as a strand crosses a row boundary.
    const float *before=cloth->height[maxI(0,j-1)],*after=cloth->height[minI(DRAPE-1,j+2)];
    float low=before[lo]<-.5f||before[hi]<-.5f?h:before[lo]+(p.x-i)*(before[hi]-before[lo]);
    float high=after[lo]<-.5f||after[hi]<-.5f?k:after[lo]+(p.x-i)*(after[hi]-after[lo]);
    float slope=clamp(50*((k-low)*(1-(p.y-j))+(high-h)*(p.y-j)),-1,1);
    float shift=clamp(depth,0,.018f)/(2+2*slope*slope);
    float radial=shift*(1-slope)/clamp(p.z-q.z,.001f,1);
    return vec(q.x*radial,q.y*radial,shift*(1+slope));
}
// Resolve the lock against the collar and shoulders in torso space.
// Transform just the correction back to the head, keeping the follicle
// and the rigid part of the crown in their original coordinates.
static Vec lockContact(const HairShape *h,Vec p,float weight){
    const Rig *r=h->rig;
    if(!r->collarWidth||weight<=0)return p;
    Vec pivot=vec(0,-.024f,.048f);
    Vec q=r->nodCos?add(pivot,headRotation(r,sub(p,pivot))):p;
    float cs=cosine(r->collarYaw),sn=sine(r->collarYaw);
    // Collar dimensions live in torso space. Undo head-only scaling
    // before rotating and account for the rise of the clavicle.
    float sx=r->shape->face?r->shape->face*.01f:.97f;
    float sy=r->shape->face?1.f:.96f;
    float x=cs*q.x*sx-sn*q.y*sy,y=sn*q.x*sx+cs*q.y*sy+.032f-r->collarLean*q.z;
    float width=r->collarWidth;
    float side=clamp(x/.13f,-1,1);
    float roll=r->expression.roll,yaw=r->expression.yaw;
    float rise=(.017f*r->greeting*clamp(side,0,1)-side*(.007f*yaw+.012f*roll))*side*side;
    float shoulder=-.067f+rise+.001f*r->expression.inhalation;
    float py=y+.005f-.018f*r->greeting*clamp(side,0,1);
    float px=x,dz=0;
    // Project along the local collar normal, then slide over the slope
    // of the trapezius. Rechecking the clearance avoids hopping at the
    // transition between the upright collar and the shoulder.
    float neck=(.052f+.023f*eased((.012f-q.z)/.043f))*width;
    float sideCurve=.026f/sq(.145f*width),foreCurve=.041f/sq(.087f*width);
    float startY=py;
    for(int j=0;j<2;j++){
        float radius=root(sq(px)+sq(py));
        float push=clamp(neck-radius,0,.028f)/clamp(radius,.001f,1);
        px+=px*push;
        py+=py*push;
        float overlap=shoulder-sideCurve*px*px-foreCurve*py*py-q.z-dz;
        if(overlap<=0)break;
        float nx=2*sideCurve*px,ny=2*foreCurve*py;
        float correction=clamp(overlap,0,.04f)/(1+nx*nx+ny*ny);
        px+=nx*correction;
        py+=ny*correction;
        dz+=correction;
    }
    Vec contact=drapeOffset(h->drape,vec(px,py-startY+y,q.z+dz));
    float dx=px-x+contact.x,dy=py-startY+contact.y;
    dz+=contact.z;
    dy+=r->collarLean*dz;
    Vec d=vec((cs*dx+sn*dy)/sx,(cs*dy-sn*dx)/sy,dz);
    if(r->nodCos){
        float z=d.x*r->tiltSin+d.z*r->tiltCos;
        d=vec(d.x*r->tiltCos-d.z*r->tiltSin,d.y*r->nodCos+z*r->nodSin,
            z*r->nodCos-d.y*r->nodSin);
    }
    return add(p,mul(d,weight));
}
// All strands on the same guide share a continuous bending field.
// Limit layer separation to keep fine strands attached to their lock.
static Vec bentGuide(const HairShape *h,int section,float u,float t,Vec *n){
    if(section){
        float end=eased((t-.58f)*2.55f);
        t+=end*(.012f+.016f*sine(17*u+section*3)+.012f*sine(37*u+section));
    }
    Vec p=guidePoint(h,section,u,t,n);
    if(!section||p.z>=.104f)return p;
    const Rig *r=h->rig;
    float bend=eased((.104f-p.z)/.193f);
    float weight=bend*(.92f+.08f*sine(21*u+section));
    int k=section-1;
    // The shorter upper mode reaches its maximum near the jaw. Its
    // contribution fades smoothly as the slower tip mode takes over.
    float mid=4*bend*(1-bend)*(.84f+.10f*sine(19*u+section));
    Vec motion=mixV(r->lockOffset[1],r->lockOffset[k],.68f);
    Vec shaft=mixV(r->lockMid[1],r->lockMid[k],.68f);
    float angle=weight*(.32f*r->lockTurn[1]+.68f*r->lockTurn[k]);
    angle+=mid*(.32f*r->lockMidTurn[1]+.68f*r->lockMidTurn[k]);
    angle/=root(1+sq(angle/.205f));
    float x=p.x,y=p.y+.018f,cs=cosine(angle),sn=sine(angle);
    // Gravity expressed in the nodding head's coordinates.
    float length=clamp(.104f-p.z,0,.22f);
    Vec offset=add(mul(shaft,mid),mul(motion,weight));
    float dx=offset.x/root(1+sq(offset.x/.026f))+weight*length*r->tiltSin;
    float dy=offset.y/root(1+sq(offset.y/.026f))-weight*length*r->nodSin;
    p.x=x*cs-y*sn+dx;
    p.y=y*cs+x*sn-.018f+dy;
    p.z+=offset.z/root(1+sq(offset.z/.010f))+(dx*dx+dy*dy)*2.4f;
    *n=vec(n->x*cs-n->y*sn,n->y*cs+n->x*sn,n->z);
    return p;
}
// Broad phase for the two crossing curtains. Sample directed separation
// at four stations down the shaft and push neighbours apart in the
// front/back direction. Interpolate the same corrections onto all fibres.
static __declspec(noinline) void separateLocks(HairShape *h){
    memset(h->separate,0,sizeof h->separate);
    for(int j=0;j<4;j++){
        Vec layer[2][9],n;
        for(int k=0;k<2;k++)for(int i=0;i<9;i++){
            float t=(k?.38f:.57f)+(k?.205f:.143f)*j;
            layer[k][i]=bentGuide(h,2+k,i*.125f,t,&n);
        }
        for(int i=0;i<9;i++)for(int l=0;l<9;l++){
            Vec d=sub(layer[1][i],layer[0][l]);
            float radius=.015f;
            float distance=sq(d.x)+sq(d.z)*.24f;
            if(distance>=sq(radius))continue;
            float push=.48f*clamp(root(sq(radius)-distance)-d.y,0,.011f);
            push*=1-distance/sq(radius);
            if(push>h->separate[0][j][l])h->separate[0][j][l]=push;
            if(push>h->separate[1][j][i])h->separate[1][j][i]=push;
        }
    }
}
static Vec separateGuide(const HairShape *h,int section,float u,float t,Vec *n){
    Vec p=bentGuide(h,section,u,t,n);
    if(section&&p.z<.104f){
        float bend=eased((.104f-p.z)/.193f);
        if(section>=2&&h->drop>.72f){
            int k=section-2;
            float v=clamp((t-(k?.38f:.57f))/(k?.205f:.143f),0,2.9999f);
            int j=(int)v;
            float a=strandCurve(h->separate[k][j],8,u*8);
            float b=strandCurve(h->separate[k][j+1],8,u*8);
            p.y+=bend*(k?1:-1)*(a+(b-a)*(v-j));
        }
    }
    return p;
}
// Estimate how much of the bent lower shaft can settle under gravity.
// Reconstruct from this pose's arc lengths so a seek needs no warmup.
// Project each segment length, transmit the shoulder reaction back up
// the shaft and retain a weak restoring force towards the styled curve.
static void settleLock(const HairShape *h,const Vec *start,Vec *out){
    Vec pos[GUIDE_ROWS];
    float length[GUIDE_ROWS];
    const Rig *r=h->rig;
    Vec down=r->nodCos?vec(-r->tiltSin*r->nodCos,-r->nodSin,-r->tiltCos*r->nodCos):vec(0,0,-1);
    pos[0]=start[0];
    for(int i=1;i<GUIDE_ROWS;i++){
        Vec edge=sub(start[i],start[i-1]);
        length[i]=root(dot(edge,edge));
        float sag=eased((.035f-start[i].z)/.108f)*sq((float)i/(GUIDE_ROWS-1));
        pos[i]=add(start[i],mul(down,.017f*sag));
    }
    for(int pass=0;pass<10;pass++){
        for(int j=1;j<GUIDE_ROWS;j++){
            int i=pass&1?j:GUIDE_ROWS-j;
            Vec d=sub(pos[i],pos[i-1]);
            float span=root(dot(d,d));
            if(span<1.e-6f)continue;
            Vec correction=mul(d,.97f*(span-length[i])/span);
            float share=i==1?1:.55f;
            pos[i]=sub(pos[i],mul(correction,share));
            if(i>1)pos[i-1]=add(pos[i-1],mul(correction,1-share));
        }
        for(int i=1;i<GUIDE_ROWS;i++){
            float freedom=eased((.034f-start[i].z)/.079f);
            Vec q=mixV(pos[i],start[i],.022f+.068f*(1-freedom));
            pos[i]=lockContact(h,q,freedom);
        }
    }
    for(int i=0;i<GUIDE_ROWS;i++)out[i]=sub(pos[i],start[i]);
}
static void settleHair(HairShape *h){
    static HairSupport support;
    Vec start[GUIDE_ROWS],n;
    for(int k=0;k<(h->drop>.72f?3:2);k++)for(int i=0;i<GUIDE_COLS;i++){
        for(int j=0;j<GUIDE_ROWS;j++)
            start[j]=separateGuide(h,k+1,i/16.f,.55f+j/16.f,&n);
        settleLock(h,start,support.displacement[k][i]);
    }
    h->settled=&support;
}
static Vec tuft(const HairShape *h,int section,float u,float t,Vec *n){
    Vec p=separateGuide(h,section,u,t,n);
    if(section&&p.z<.104f){
        if(h->settled&&t>.55f){
            float col=clamp(16*u,0,16),row=clamp(16*(t-.55f),0,8);
            int i=minI((int)col,GUIDE_COLS-2),j=minI((int)row,GUIDE_ROWS-2);
            const Vec *a=h->settled->displacement[section-1][i]+j;
            const Vec *b=h->settled->displacement[section-1][i+1]+j;
            Vec d=mixV(mixV(a[0],a[1],row-j),mixV(b[0],b[1],row-j),col-i);
            p=add(p,mul(d,eased((.033f-p.z)/.085f)));
        }
        p=lockContact(h,p,eased((.104f-p.z)/.193f));
    }
    return p;
}
// Longitudinal reflection from a strand. Tangents include the posed
// head rotation and non-uniform scale. Two shifted lobes approximate
// the cuticle reflection and the broader internal reflection.
static float strandSheen(Rig *r,Vec point,Vec tangent,Vec normal,float shift){
    if(r->nodCos){
        tangent=headRotation(r,tangent);
        normal=headRotation(r,normal);
    }
    Vec d=vec(tangent.x*r->scale.x,tangent.y*r->scale.y,tangent.z*r->scale.z);
    if(r->basis)d=rotateAxes(r->basis,d);
    Vec t=unit(vec(d.x*r->cs-d.y*r->sn,d.x*r->sn+d.y*r->cs,d.z));
    Vec n=normalOf(r,normal),v=unit(sub(r->eye,point));
    Vec halfWay=unit(add(v,r->light));
    float along=dot(t,halfWay),across=dot(n,halfWay);
    float primary=clamp(1-sq(along+(.052f+shift)*across),0,1);
    float secondary=clamp(1-sq(along-(.151f-shift)*across),0,1);
    primary=sq(sq(sq(primary)));
    primary=sq(sq(sq(primary)));
    secondary=sq(sq(sq(sq(secondary))));
    float facing=clamp(dot(n,v),0,1),lit=dot(n,r->light);
    float rim=sq(1-facing),transmit=rim*eased(.2f-lit)*eased(.24f-dot(v,r->light));
    // A thin cylinder passes more backlight when the tangent crosses
    // the light ray than when the key travels along the shaft.
    float scatter=clamp(1-sq(dot(t,r->light)),0,1);
    transmit*=.26f+1.25f*scatter;
    float spec=(primary*.77f+secondary*.33f)*eased(.65f+lit)*(.82f+.18f*rim);
    return spec+.84f*transmit;
}
// Locks and individual fibres share an actor-local path. Keep the same
// guide when the other layers are culled, reordered or sampled more often.
typedef struct {float u,phase,span,lift,length,comb,shade;} LockPath;
static int lockCount(int section){return section==0?60:section==1?40:section==2?20:18;}
static LockPath lockPath(const HairShape *h,int section,int index){
    U32 seed=h->identity^((index+1)*2891336453u+497u*section);
    LockPath q;
    q.u=(index+.22f+.56f*random01(&seed))/lockCount(section);
    q.phase=6.28f*random01(&seed);
    q.span=(section==0?.0058f:section==1?.0049f:.0037f)*(.66f+.55f*random01(&seed));
    q.lift=.0015f+.0025f*random01(&seed);
    q.length=section?.965f+.117f*random01(&seed):.64f+.31f*random01(&seed);
    if(section){
        // A curved group emerges from the undercoat. The follicle,
        // direction and offset belong to the actor, not the camera.
        q.lift+=.0025f+.0023f*sine(q.phase*1.6f);
        q.length-=.026f;
    }else q.lift*=1.34f;
    q.comb=section?.014f*sine(q.phase):h->shortCut?.116f:(q.u>.5f?-.082f:.082f);
    q.shade=.13f+.68f*random01(&seed);
    return q;
}
// Tangential lag remaining after the main curtain has moved. The
// roots stay planted. Short hair responds to the faster mode only.
static Vec filamentLag(const HairShape *h,int section,float t,Vec n,float freedom){
    const Rig *r=h->rig;
    int k=section?section-1:1;
    Vec motion=r->lockMid[k];
    if(section)motion=sub(r->lockOffset[k],motion);
    motion=sub(motion,mul(n,dot(n,motion)));
    float limit=section?.0042f:.00145f;
    float bend=eased(t*2.3f)*(section?.23f:.19f)*freedom;
    Vec v=mul(motion,bend);
    return mul(v,1/root(1+dot(v,v)/sq(limit)));
}
static Vec followLock(const HairShape *h,const LockPath *q,int section,float t,Vec *n){
    float s=q->u+q->comb*t+.003f*sine(q->phase+t*7);
    float along=section?t*q->length:.133f+t*(q->length-.133f);
    Vec p=tuft(h,section,s,along,n);
    if(section){
        float lower=eased((t-.38f)*2.1f);
        float turn=sine(q->phase+4.9f*t);
        Vec across=vec(-n->y,n->x,0);
        p=add(p,mul(across,.0055f*lower*turn));
        p=add(p,mul(*n,lower*(.0025f+.0035f*sine(8*t+q->phase))));
        // Release each group into a different shallow arc before it
        // meets the shoulder. The last centimetres fan over the cloth.
        float end=eased((t-.74f)*3.8f);
        float roll=sine(q->phase+1.7f);
        p=add(p,mul(*n,end*(.0019f+.0023f*roll)));
        p.y+=end*(.0042f+.0038f*turn);
        p.z+=end*(.0011f+.0028f*roll);
    }
    return add(p,filamentLag(h,section,t,*n,.55f+.41f*q->shade));
}
// Approximate attenuation inside a clump. The grazing path is longer
// through the buried roots; exposed fibres keep their rim highlights.
static float fibreLight(float depth,float cosineLight){
    float path=depth/(.32f+.68f*absF(cosineLight));
    return 1/(1+.54f*path+.12f*path*path);
}
// Accumulate projected coverage of the *posed* hair, including narrow
// ribbons smaller than a shadow-map texel. Depth increases towards the
// key. One 768 KiB volume is reused across actors, never across frames.
enum { LIGHT_EDGE=64, LIGHT_PLANES=48, LIGHT_SLICE=LIGHT_EDGE*LIGHT_EDGE };
typedef struct {
    Vec origin,x,y,z;
    float density[LIGHT_PLANES*LIGHT_SLICE];
} FibreVolume;
static FibreVolume fibreVolume;
static void startFibres(Vec origin,Vec key){
    FibreVolume *f=&fibreVolume;
    Vec x=unit(cross(key,absF(key.z)<.98f?vec(0,0,1):vec(0,1,0)));
    f->origin=origin;
    f->x=mul(x,LIGHT_EDGE/.44f);
    f->y=mul(cross(key,x),LIGHT_EDGE/.44f);
    f->z=mul(key,LIGHT_PLANES/.44f);
    memset(f->density,0,sizeof f->density);
}
static Vec fibrePosition(Vec point){
    const FibreVolume *f=&fibreVolume;
    Vec p=sub(point,f->origin);
    return vec(dot(f->x,p)+.5f*(LIGHT_EDGE-1),dot(f->y,p)+.5f*(LIGHT_EDGE-1),
               dot(f->z,p)+.5f*(LIGHT_PLANES-1));
}
static BOOL onGrid(Vec p){
    return p.x>=0&&p.y>=0&&p.z>=0&&p.x<LIGHT_EDGE-1&&p.y<LIGHT_EDGE-1&&p.z<LIGHT_PLANES-1;
}
static void depositFibre(Vec p,float mass){
    if(!onGrid(p))return;
    int i=(int)p.x,j=(int)p.y,k=(int)p.z;
    float u=p.x-i,v=p.y-j,w=p.z-k;
    for(int z=0;z<2;z++){
        float *cell=fibreVolume.density+(k+z)*LIGHT_SLICE+j*LIGHT_EDGE+i;
        float fill=mass*(z?w:1-w);
        cell[0]+=fill*(1-u)*(1-v);cell[1]+=fill*u*(1-v);
        cell[LIGHT_EDGE]+=fill*(1-u)*v;cell[LIGHT_EDGE+1]+=fill*u*v;
    }
}
static void integrateFibres(void){
    // Integrate towards smaller depths, then apply the bias when reading.
    for(int k=LIGHT_PLANES-1;k>0;k--){
        float *above=fibreVolume.density+k*LIGHT_SLICE,*below=above-LIGHT_SLICE;
        for(int i=0;i<LIGHT_SLICE;i++)below[i]+=above[i];
    }
}
static float fibreOpacity(Vec p){
    // One layer of bias discards the receiver and the adjacent triangle
    // of a ribbon. Use the same continuous filter for splats and reads.
    p.z+=1;
    if(!onGrid(p))return 0;
    int i=(int)p.x,j=(int)p.y,k=(int)p.z;
    float u=p.x-i,v=p.y-j,w=p.z-k;
    float sum=0;
    for(int z=0;z<2;z++){
        const float *cell=fibreVolume.density+(k+z)*LIGHT_SLICE+j*LIGHT_EDGE+i;
        float a=cell[0]+u*(cell[1]-cell[0]);
        float b=cell[LIGHT_EDGE]+u*(cell[LIGHT_EDGE+1]-cell[LIGHT_EDGE]);
        sum+=(a+v*(b-a))*(z?w:1-w);
    }
    return sum/(1+sum);
}
static void shadeFibre(Vertex *v){
    float shade=fibreOpacity(fibrePosition(v->p));
    if(v->sheen>0)v->sheen*=1-.84f*shade;
    // Preserve negative scalp tags and backlighting on the reverse side.
    if(v->light>0)v->light*=1-.74f*shade;
}
static void layerFibres(Rig *r,int first){
    startFibres(world(r,vec(0,-.017f,.064f)),r->light);
    Mesh *mesh=r->mesh;
    for(int i=first;i<mesh->count;i++){
        const Facet *f=mesh->faces+i;
        Vec a=fibrePosition(f->a.p),b=fibrePosition(f->b.p),c=fibrePosition(f->c.p);
        Vec d=sub(b,a),e=sub(c,a);
        float area=.5f*absF(d.x*e.y-d.y*e.x);
        BOOL single=f->material==ROOT_MAP||(f->material==LOCK_MAP&&f->a.bounce<0);
        float mass=clamp(area,0,2)*(single?.72f:.49f);
        if(mass>.00001f)depositFibre(mul(add(add(a,b),c),1.f/3),mass);
    }
    integrateFibres();
    for(int i=first;i<mesh->count;i++){
        Facet *f=mesh->faces+i;
        shadeFibre(&f->a);shadeFibre(&f->b);shadeFibre(&f->c);
    }
}
static BOOL fibreVolumeTest(void){
    Vec zero={0},key=vec(0,1,0);
    startFibres(zero,key);
    Vec centre=vec(25,22,20),back=vec(25,22,12);
    depositFibre(centre,.5f);
    depositFibre(vec(25,22,27),.5f);
    integrateFibres();
    float buried=fibreOpacity(back);
    if(absF(buried-.5f)>.00001f||absF(fibreOpacity(centre)-1/3.f)>.00001f||
       fibreOpacity(vec(25,22,27))||fibreOpacity(vec(26,22,12))||
       absF(fibreOpacity(vec(25.5f,22,12))-1/3.f)>.00001f)return FALSE;
    startFibres(zero,key);
    if(fibreOpacity(back))return FALSE;
    // Reverse the key while keeping both the receiver and occluder
    // fixed. Only an intervening lock may dim the receiver.
    Vec at=vec(0,.040f,0);
    for(int i=0;i<2;i++){
        startFibres(zero,mul(key,i?-1.f:1.f));
        depositFibre(fibrePosition(at),2);
        integrateFibres();
        Vertex v={.light=1,.sheen=.5f};
        shadeFibre(&v);
        if(i?(v.light!=1||v.sheen!=.5f):(v.light>.8f||v.sheen>.4f))return FALSE;
    }
    return TRUE;
}
// Project the preceding width into the current tangent plane before
// turning towards the local surface. A bent tip can cross its supporting
// normal, where a bare cross product would reverse the entire ribbon.
static Vec carryWidth(Vec previous,Vec n,Vec tangent){
    Vec axis=unit(tangent),w=cross(n,axis);
    Vec carry=sub(previous,mul(axis,dot(axis,previous)));
    if(dot(carry,carry)<.0001f)return unit(w);
    carry=unit(carry);
    if(dot(carry,w)<0)w=mul(w,-1);
    return unit(add(mul(carry,.63f),w));
}
// Small convex sections give locks thickness and rounded shoulders.
// Keep the edges buried in the undercoat and split their tips at
// different lengths, with a separate deterministic seed per section.
static void hairLocks(Rig *r,const HairShape *h,int section,U32 hair){
    int count=lockCount(section);
    int steps=section==0?14:18;
    for(int i=0;i<count;i++){
        LockPath path=lockPath(h,section,i);
        float span=path.span,lift=path.lift,shade=path.shade;
        Vertex prev[4];
        Vec prior={0},width={0};
        for(int j=0;j<=steps;j++){
            float t=(float)j/steps;
            float taper=eased(t*6)*eased((1-t)*(section?4.5f:4));
            Vec n,p=followLock(h,&path,section,t,&n);
            Vec tangent=j?sub(p,prior):vec(0,0,section?-1.f:1.f);
            width=carryWidth(width,n,tangent);
            prior=p;
            Vertex last={0},corner={0};
            for(int k=0;k<4;k++){
                float a=(k-1.5f)/1.5f;
                Vec q=add(p,mul(width,a*span*taper));
                q=add(q,mul(n,(lift*(1-a*a)-.00065f)*taper-(section?0:.005f*(1-eased(5*t)))));
                if(section&&q.z<.042f)q=lockContact(h,q,eased((.042f-q.z)/.100f));
                Vec normal=unit(add(n,mul(width,a*.65f)));
                Vertex v=hairVertex(r,q,normal);
                float transmission=fibreLight(.16f+.46f*a*a+.28f*(1-t),v.light);
                v.light*=.68f+.32f*transmission;
                v.sheen=taper*(.73f+.43f*shade)*transmission*strandSheen(r,v.p,tangent,normal,.035f*a);
                if(section){
                    v.u=shade+a*.052f;v.v=t;v.bounce=0;
                }
                if(j&&k){
                    int mat=section?LOCK_MAP:HAIR_MAP;
                    emit(r,corner,prev[k],v,hair,mat);
                    emit(r,corner,v,last,hair,mat);
                }
                if(j)corner=prev[k];
                last=prev[k]=v;
            }
        }
    }
}
// At the end of a lock the common section narrows, but the individual
// fibres continue on different arcs. Hold the root and midshaft fixed.
static float tipStation(float t,float phase,float drift){
    return t+eased((t-.60f)*2.5f)*(.008f+.038f*sine(3*phase)+.018f*drift);
}
// Grow tapered ribbons along scalp, nape and temple guides. The width
// vector is transported in strand space. No camera-facing billboards or
// per-frame random seed, so the geometry stays fixed during a head turn.
static void strands(Rig *r,const HairShape *h,int section,U32 *seed,U32 hair){
    int count=section==0?196:section==1?264:section==2?166:102;
    for(int i=0;i<count;i++){
        float u=(i+random01(seed))/count;
        LockPath path=lockPath(h,section,(i*lockCount(section))/count);
        BOOL freeFibre=(i%4)==0;
        float phase=random01(seed)*6.28f,drift=random01(seed)-.5f;
        float loose=.00025f+.00135f*random01(seed);
        float length=.988f+.068f*random01(seed);
        float size=.00014f+.00017f*random01(seed);
        if(section==3)size*=.75f;
        if(section){length+=.043f*random01(seed);loose*=1.82f;}
        if(i%7==0){loose*=2.0f;size*=.83f;}
        if(section==2&&i%5==0){loose+=.003f;length+=.035f;}
        float shade=random01(seed);
        if(!freeFibre)shade=.59f*path.shade+.41f*shade;
        float tilt=h->shortCut?.16f:(u>.5f?-.14f:.14f);
        int steps=section==2?24:section==3?22:16;
        Vertex strand[2];
        Vec prior={0},shaft={0},width={0},across={0};
        for(int j=0;j<=steps;j++){
            float t=(float)j/steps;
            Vec n,p;
            if(freeFibre){
                float curve=.0035f*sine(phase+8*t)+drift*.012f*t;
                if(!section)curve+=tilt*t*eased((.38f-absF(u-.5f))/.24f);
                p=tuft(h,section,u+curve,t*length,&n);
                p=add(p,filamentLag(h,section,t,n,1.42f));
                p=add(p,mul(n,loose*(.62f+.38f*sine(phase+t*7))*eased(t*10)));
            }else{
                float s=section?tipStation(t,phase,drift):t*(.955f+.065f*length);
                p=followLock(h,&path,section,s,&n);
                float f=clamp(1.48f*drift+.12f*sine(phase+t*6),-1,1);
                float taper=eased(t*6)*eased((1-t)*(section?4.5f:4));
                float crest=(path.lift*(1-f*f)-.00065f)*taper;
                float fan=loose*eased(t*5)*(.54f+.46f*sine(phase+t*7));
                float tip=section?eased((t-.70f)*3.4f):0;
                fan+=tip*(.0012f+.0022f*sine(phase+3*t));
                float bury=section?0:.005f*(1-eased(5*t));
                p=add(p,mul(n,crest+fan-bury));
                Vec centreline=j?sub(p,shaft):vec(0,0,section?-1.f:1.f);
                across=carryWidth(across,n,centreline);
                shaft=p;
                float spread=f*path.span*taper+drift*loose*eased((t-.57f)*3);
                spread+=tip*(.007f*drift+.0018f*sine(phase+5*t));
                p=add(p,mul(across,spread));
                p=add(p,filamentLag(h,section,t,n,drift*.56f));
            }
            if(section&&p.z<.092f)p=lockContact(h,p,eased((.104f-p.z)/.193f));
            Vec tangent=j?sub(p,prior):vec(0,0,section?-1.f:1.f);
            float taper=eased((1-t)*(section?7.4f:8))*eased(t*12);
            width=carryWidth(width,n,tangent);
            Vec d=mul(width,size*taper);
            prior=p;
            Vertex left=sample(r,sub(p,d),n,shade,t),right=sample(r,add(p,d),n,shade,t);
            left.bounce=right.bounce=-1;
            float transmission=fibreLight(freeFibre?.035f:.14f+.38f*(1-t),left.light);
            left.light*=.68f+.32f*transmission;right.light=left.light;
            left.sheen=right.sheen=transmission*(.59f+.75f*shade)*strandSheen(r,left.p,tangent,n,.13f*drift);
            strip(r,strand,j,left,right,hair,LOCK_MAP);
        }
    }
}
// A few small hairs emerge from the skin before the dense crown begins.
// Their feet follow the same cross-sections as the head. Direction and
// length vary per follicle, staying fixed in the actor's coordinates.
static void hairlineFibres(Rig *r,const HairShape *h,int detail){
    U32 seed=0x59bc^h->identity;
    int count=detail==2?540:108,steps=detail==2?6:3;
    for(int i=0;i<count;i++){
        // A follicular group shares its origin but not its tip.
        float baseAngle=3.36f*((3*(i/3)+1.5f)/count-.5f);
        float a=baseAngle+.012f*(random01(&seed)-.5f);
        float side=a>0?1.f:-1.f;
        float temple=mound(absF(a)-1.19f,0,.38f,1);
        // Most terminal roots end near the visible border. Keep the
        // length distribution continuous, with only sparse outliers.
        float reach=random01(&seed);
        float spread=.0007f+(.0067f+.0036f*temple)*reach*reach;
        float flow=clamp((.07f*sine(a)-h->part)*75,-1,1);
        float angle=(h->shortCut?side:flow)*(-.01f+.16f*random01(&seed))-.035f*h->sign;
        float width=.00008f+.00015f*random01(&seed);
        float height=.00045f+.0013f*random01(&seed);
        float phase=random01(&seed)*6.28f;
        Vec n,base=hairCap(h,a,0,&n);
        float endZ=base.z+.004f+.006f*random01(&seed);
        // Blend from the scalp onto the lifted swept hair. The ramp
        // follows each follicle instead of ending all roots on one row.
        Vec cap=base;
        if(!h->shortCut)cap=hairCap(h,a+.65f*angle,.105f+.049f*reach,&n);
        float offset=.5f+random01(&seed)*(2.1f+1.4f*temple);
        Vertex prev[2];
        Vec last={0};
        for(int j=0;j<=steps;j++){
            float t=(float)j/steps;
            float z=base.z-spread+t*(endZ-base.z+spread);
            float arc=a+angle*(t-.35f)+.018f*sine(phase+t*5);
            Vec axis=vec(sine(arc),cosine(arc),0);
            Vec p=headPoint(r,arc,z,!h->shortCut);
            p=add(p,mul(axis,.00045f+height*sine(t*PI)));
            if(!h->shortCut)p=mixV(p,cap,eased((t-.48f)/.52f));
            Vec tangent=j?sub(p,last):vec(0,0,1);
            Vec d=mul(unit(cross(axis,tangent)),width*sine(PI*t));
            last=p;
            // Sample slightly higher along the photographed hairline for
            // local root pigment without high-contrast stippling.
            Vertex left=hairVertex(r,sub(p,d),axis),right=hairVertex(r,add(p,d),axis);
            left.sheen=right.sheen=.34f*strandSheen(r,left.p,tangent,axis,0);
            left.bounce+=offset*(.3f+1.8f*t);
            right.bounce=left.bounce;
            strip(r,prev,j,left,right,r->makeup->hair,ROOT_MAP);
        }
    }
}
// The small hairs below a swept part fall towards the ear. Anchor
// them on the measured hairline and let them end at different heights.
static void templeFibres(Rig *r,const HairShape *h,U32 hair){
    U32 seed=51879^h->identity;
    for(int i=0;i<130;i++){
        float u=(i+random01(&seed))/130;
        float a=h->sign*(.62f+.55f*u);
        Vec n,root=hairCap(h,a,0,&n);
        float reach=.010f+.017f*u+.012f*random01(&seed);
        float brow=.001f*r->features->eyeZ+.023f;
        float margin=clamp(root.z+.008f-brow,.006f,reach);
        reach=margin+(reach-margin)*eased((u-.29f)*1.87f);
        float drift=.14f+.23f*random01(&seed);
        float lift=.0009f+.0016f*random01(&seed);
        float width=.00013f+.00023f*random01(&seed);
        float offset=2+9*random01(&seed);
        float phase=6.28f*random01(&seed);
        Vertex prev[2];
        Vec last={0};
        for(int j=0;j<=10;j++){
            float t=.1f*j;
            float z=root.z+.008f-t*reach;
            float arc=a+h->sign*(drift*t+.019f*sine(phase+5*t));
            Vec axis=vec(sine(arc),cosine(arc),0);
            Vec p=headPoint(r,arc,z,TRUE);
            p=add(p,mul(axis,.0008f+lift*sine(PI*t*.86f)));
            Vec tangent=j?sub(p,last):vec(0,0,-1);
            Vec d=mul(unit(cross(axis,tangent)),width*sine(PI*t));
            last=p;
            Vertex left=hairVertex(r,sub(p,d),axis),right=hairVertex(r,add(p,d),axis);
            left.sheen=right.sheen=.42f*strandSheen(r,left.p,tangent,axis,0);
            left.bounce+=offset*(1.4f-.7f*t);
            right.bounce=left.bounce;
            strip(r,prev,j,left,right,hair,ROOT_MAP);
        }
    }
}
// Let a shorter, sparser fan grow beside the uncovered ear on a long cut.
static void sideburnFibres(Rig *r,const HairShape *h,U32 hair){
    U32 seed=3984^h->identity;
    int count=h->shortCut?76:54;
    for(int side=-1;side<=1;side+=2)for(int i=0;i<count;i++){
        float u=(i+random01(&seed))/count;
        float a=side*(1.038f+.393f*u);
        Vec n,base=hairCap(h,a,0,&n);
        float reach=.007f+.010f*random01(&seed)+.008f*mound(u-.78f,0,.33f,1);
        if(!h->shortCut)reach*=.83f;
        float sweep=.018f+.081f*random01(&seed);
        float phase=random01(&seed)*6.28f;
        float width=.00010f+.00011f*random01(&seed);
        float tint=.10f+.63f*random01(&seed);
        Vertex prev[2];
        Vec prior={0};
        for(int j=0;j<=7;j++){
            float t=j/7.f;
            float angle=a+side*(sweep*t*(1.23f-u)+.015f*sine(phase+4*t));
            float z=base.z+.008f-t*reach;
            Vec normal=vec(sine(angle),cosine(angle),0);
            Vec p=add(headPoint(r,angle,z,!h->shortCut),mul(normal,.0005f+.0022f*sine(t*PI)));
            Vec tangent=j?sub(p,prior):vec(0,0,-1);
            Vec d=mul(unit(cross(normal,tangent)),width*sine(PI*t));
            prior=p;
            Vertex l=sample(r,sub(p,d),normal,tint,t),b=sample(r,add(p,d),normal,tint,t);
            l.bounce=b.bounce=-1;
            l.sheen=b.sheen=.34f*strandSheen(r,l.p,tangent,normal,0);
            strip(r,prev,j,l,b,hair,LOCK_MAP);
        }
    }
}
// The root strip has no specular lobe. Carry its scalp exposure in the
// negative half of the interpolated sheen channel, reaching zero before
// the cap starts to shine. A shared vertex now agrees across both rows.
static float scalpExposure(float t,float y){
    return eased((.073f-t)/.075f)*eased((y+.004f)/.021f);
}
static void fittedHair(Rig *r,int detail,U32 hair){
    int firstFibre=r->mesh->count;
    HairShape h;
    measureHair(&h,r->makeup);
    h.rig=r;
    h.drape=h.shortCut?NULL:captureDrape(r);
    h.settled=NULL;
    if(!h.shortCut&&h.drop>.72f)separateLocks(&h);
    if(h.drape)settleHair(&h);
    int samples=detail==2?100:40;
    static Vertex ring[101];
    U32 seed=425^h.identity;

    for(int section=0;section<(h.shortCut?1:h.drop>.72f?4:3);section++){
        int steps=detail==2?26:11;
        int first=section?0:-1;
        int count=section==3?samples/2:section==2?samples/2:samples;
        int mat=section?LOCK_MAP:HAIR_MAP;
        for(int row=first;row<=steps;row++){
            Vertex prev={0},last={0};
            for(int j=0;j<=count;j++){
                float u=(float)j/count,t=(float)row/steps;
                // Recess the continuous foundation before the tips. The
                // final silhouette is made of independent tapered locks.
                float recess=detail==2?.074f+.017f*sine(29*u+section)+.012f*sine(71*u):.032f+.015f*sine(29*u+section);
                if(detail==2&&section)recess+=.032f+.022f*sine(47*u+section)+.009f*sine(97*u);
                float retreat=section?eased((t-.64f)/.36f)*recess:0;
                Vec n,p=tuft(&h,section,u,t-retreat,&n);
                Vertex v=hairVertex(r,p,n);
                if(!section&&row<=1)v.sheen=-scalpExposure(t,p.y);
                if(row>1){
                    Vec unused;
                    Vec prior=tuft(&h,section,u,t-retreat-.5f/steps,&unused);
                    float coverage=section?.26f*eased((t-.05f)*5):.45f;
                    v.sheen=coverage*strandSheen(r,v.p,sub(p,prior),n,0);
                }
                if(section){
                    v.u=section==1?.5f+.46f*cosine(6*PI*u)+.029f*sine(11*t+7*u):u;
                    v.v=t;v.bounce=0;
                }
                if(row>first&&j){
                    emit(r,last,ring[j],v,hair,mat);
                    emit(r,last,v,prev,hair,mat);
                }
                if(row>first)last=ring[j];
                prev=ring[j]=v;
            }
        }
        if(detail==2)hairLocks(r,&h,section,hair);
    }
    // Composite subpixel hairs after the opaque scalp and all locks.
    if(detail==2)for(int section=0;section<(h.shortCut?1:h.drop>.72f?4:3);section++)
        strands(r,&h,section,&seed,hair);
    hairlineFibres(r,&h,detail);
    if(detail==2&&!h.shortCut)templeFibres(r,&h,hair);
    if(detail==2)sideburnFibres(r,&h,hair);
    if(detail==2)layerFibres(r,firstFibre);
}
static __declspec(noinline) BOOL drapeTest(void){
    // A flat jacket crossing the polar seam must only lift the strand.
    static Rig rig;
    Shape shape={.face=100};
    Facet faces[2]={0};
    Mesh mesh={.faces=faces,.count=2};
    rig.mesh=&mesh;rig.shape=&shape;
    rig.scale=vec(1,1,1);rig.cs=1;rig.collarWidth=1;
    faces[0].material=faces[1].material=CLOTH;
    faces[0].a.p=faces[1].a.p=vec(.078f,-.070f,-.090f);
    faces[0].b.p=vec(.145f,-.087f,-.090f);
    faces[0].c.p=faces[1].b.p=vec(.145f,.023f,-.090f);
    faces[1].c.p=vec(.078f,.006f,-.090f);
    const CollarField *cloth=captureDrape(&rig);
    Vec q=vec(.112f,-.001f,-.096f);
    Vec one=drapeOffset(cloth,q);
    q.y=-q.y;
    Vec two=drapeOffset(cloth,q);
    // The two oblique chart axes give a 0.7 mm vertical clearance.
    // A sloping tip hangs slightly above the measured garment. It
    // should settle with the root pinned, then rise with the jacket.
    HairShape guide={.rig=&rig,.drape=cloth};
    Vec path[GUIDE_ROWS],sag[GUIDE_ROWS],lift[GUIDE_ROWS];
    for(int j=0;j<GUIDE_ROWS;j++)
        path[j]=vec(.083f+.043f*sq(j*.125f),-.032f,-.005f-.0099f*j);
    settleLock(&guide,path,sag);
    for(int j=0;j<2;j++){
        faces[j].a.p.z+=.012f;faces[j].b.p.z+=.012f;faces[j].c.p.z+=.012f;
    }
    guide.drape=captureDrape(&rig);
    settleLock(&guide,path,lift);
    WCHAR report[128];
    wsprintfW(report,L"Hair: tip sag %d um, jacket lift %d um, adjacent response %d um\r\n",
        (int)(-sag[8].z*1.e6f),(int)(lift[8].z*1.e6f),(int)((lift[7].z-sag[7].z)*1.e6f));
    logLine(report);
    if(dot(sag[0],sag[0])||sag[8].z>=-.0001f||path[8].z+sag[8].z<-.0901f)return FALSE;
    if(dot(lift[0],lift[0])||lift[8].z<.005f||lift[7].z<=sag[7].z)return FALSE;
    if(absF(one.z-.0067f)>.0001f||absF(one.z-two.z)>.00001f||absF(two.x)>.00001f)return FALSE;
    // The same section through a vertical roll should slide outwards.
    faces[0].material=faces[1].material=RIB;
    faces[0].a.p=faces[1].a.p=vec(.064f,-.050f,-.086f);
    faces[0].b.p=vec(.064f,-.014f,-.086f);
    faces[0].c.p=faces[1].b.p=vec(.064f,-.014f,-.008f);
    faces[1].c.p=vec(.064f,-.050f,-.008f);
    q=vec(.062f,0,-.038f);
    Vec roll=drapeOffset(captureDrape(&rig),q);
    mesh.count=0;
    Vec gone=drapeOffset(captureDrape(&rig),q);
    rig.mesh=NULL;rig.shape=NULL;
    return roll.x>.005f&&roll.x<.007f&&absF(roll.z)<.00001f&&!dot(gone,gone);
}
BOOL hairLayerTest(void){
    if(!drapeTest()||!fibreVolumeTest())return FALSE;
    Vec width=vec(1,0,0);
    for(int j=-4;j<=4;j++){
        Vec axis=unit(vec(0,1,j*.05f));
        width=carryWidth(width,vec(0,1,0),axis);
        if(width.x<.99f||absF(dot(width,axis))>.00001f)return FALSE;
    }
    float prior=0;
    for(int i=1;i<=32;i++){
        float t=i/32.f;
        float a=tipStation(t,.5f,.45f),b=tipStation(t,-.5f,-.45f);
        if((t<=.60f&&(a!=t||b!=t))||b<=prior||(i==32&&a-b<.080f))return FALSE;
        prior=b;
    }
    Projection side={.u=128,.v=100,.scale=1};
    U32 *crop=allocate(PHOTO_PIXELS*sizeof(U32));
    for(int i=0;i<PHOTO_PIXELS;i++)crop[i]=0x32221d;
    for(int y=100;y<140;y++)for(int x=80;x<176;x++)crop[y*256+x]=0xbc846d;
    float seen=exposedEar(&side,crop);
    side.mirror=TRUE;
    float flipped=exposedEar(&side,crop);
    for(int y=100;y<140;y++)for(int x=140;x<176;x++)crop[y*256+x]=0x32221d;
    float hidden=exposedEar(&side,crop);
    if(seen<.99f||flipped!=seen||hidden>0||exposedEar(&side,NULL)){release(crop);return FALSE;}
    float baseCover=scalpExposure(0,.06f),middle=scalpExposure(1/26.f,.06f);
    if(baseCover<.98f||middle<.3f||middle>.65f||scalpExposure(2/26.f,.06f)||scalpExposure(0,-.01f)){
        release(crop);return FALSE;
    }
    // The silhouette must follow the calibrated side, not the camera.
    Makeup m={0};
    m.eye=110;m.hairGuide=crop;m.map[0]=(Projection){.u=128,.v=100,.scale=1};
    for(int i=0;i<PHOTO_PIXELS;i++)crop[i]=0x999999;
    for(int y=65;y<96;y++)for(int x=22;x<=42;x++)crop[y*256+x]=0x32221d;
    float left=lockWidth(&m,1,1,0,78),right=lockWidth(&m,1,0,0,78);
    m.map->mirror=TRUE;
    float mirrored=lockWidth(&m,1,0,0,78);
    memset(crop,0,PHOTO_PIXELS*sizeof *crop);
    float dark=lockWidth(&m,1,0,0,78);
    release(crop);
    if(left<.012f||right||dark||absF(mirrored-left)>.0011f)return FALSE;
    HairShape flat={0},loft={0};
    Vec n;
    for(int i=0;i<7;i++)loft.fullness[1][i]=left;
    Vec rootA=fallPoint(&flat,0,0,&n),rootB=fallPoint(&loft,0,0,&n);
    Vec midA=fallPoint(&flat,0,.34f,&n),midB=fallPoint(&loft,0,.34f,&n);
    if(dot(sub(rootA,rootB),sub(rootA,rootB))>1.e-12f||midB.x-midA.x<.008f)return FALSE;
    static Rig rig;
    HairShape h={0};
    h.rig=&rig;h.identity=7123321;h.shortCut=1;
    rig.lockMid[1]=vec(.006f,.003f,-.004f);
    rig.lockOffset[1]=vec(-.019f,.010f,.005f);
    Vec normal=vec(0,1,0);
    Vec anchor=filamentLag(&h,0,0,normal,1);
    Vec close=filamentLag(&h,0,1,normal,1);
    Vec loose=filamentLag(&h,2,1,normal,1);
    if(dot(anchor,anchor)||close.y||loose.y||close.x<=0||loose.x>=0||
        dot(close,close)>sq(.001451f)||dot(loose,loose)>sq(.004201f))return FALSE;
    if(!(fibreLight(.06f,.2f)>fibreLight(.85f,.2f)&&fibreLight(.8f,.05f)<fibreLight(.8f,1)))return FALSE;
    LockPath a=lockPath(&h,0,17);
    h.identity++;
    LockPath b=lockPath(&h,0,17);
    h.identity--;
    LockPath replay=lockPath(&h,0,17);
    if(digest(&a,sizeof a)!=digest(&replay,sizeof replay)||a.phase==b.phase)return FALSE;
    // Lighting is invariant if all axes, including the falling head,
    // move together. A normal-only rotation gives the wrong highlight.
    Vec tangent=unit(vec(.83f,0,.37f));
    rig.scale=vec(1,1,1);rig.cs=1;rig.eye=vec(0,1,0);
    rig.light=unit(vec(0,.9f,.1f));
    Vec zero={0};
    float base=strandSheen(&rig,zero,tangent,normal,0);
    Axes basis={vec(0,1,0),vec(-1,0,0),vec(0,0,1)};
    rig.basis=&basis;
    rig.eye=rotateAxes(&basis,rig.eye);rig.light=rotateAxes(&basis,rig.light);
    float turned=strandSheen(&rig,zero,tangent,normal,0);
    rig.basis=NULL;
    if(base<.2f||absF(base-turned)>.00001f)return FALSE;
    WCHAR line[128];
    wsprintfW(line,L"Hair: anchor 0 um, short %d um, curtain %d um, rotation PASS\r\n",
        (int)(1000000*root(dot(close,close))),(int)(1000000*root(dot(loose,loose))));
    logLine(line);
    return TRUE;
}
static void hairMesh(Rig *r,int longHair,int detail,U32 hair){
    if(r->makeup){fittedHair(r,detail,hair);return;}
    int sides=detail==2?64:detail?36:20,rows=detail==2?14:9;
    Vertex ring[65];
    for(int i=0;i<=rows;i++){
        Vertex prev={0},last={0};
        for(int j=0;j<=sides;j++){
            float u=(float)j/sides,t=(float)i/rows;
            Vec n;
            Vec p=crown(r,(u-.5f)*2*PI,t,longHair,&n);
            Vertex v=sample(r,p,n,3*u+.042f*sine(PI*t),t*.58f);
            if(i&&j){
                U32 strand=mixColor(hair,0xa57251,(j*19%7)*(r->shape->hair?3:5));
                emit(r,last,ring[j],v,strand,HAIR_FIBER);emit(r,last,v,prev,strand,HAIR_FIBER);
            }
            if(i)last=ring[j];
            ring[j]=v;prev=v;
        }
    }
    // Tapered hairline fibres cover the hard boundary of the base cap.
    if(detail>1){
        U32 seed=711;
        for(int j=0;j<140;j++){
            float alpha=-1.58f+(j+random01(&seed))*.0225f;
            float distance=.20f+.29f*random01(&seed);
            U32 color=mixColor(hair,0x98684a,(int)(random01(&seed)*62));
            Vertex pair[2];
            for(int i=0;i<=8;i++){
                float t=i/8.f,v=t*distance-.012f*sine(j*.51f);
                float a=alpha+.025f*sine(PI*t+j);
                Vec n;
                Vec q=crown(r,a,v,longHair,&n);
                q=add(q,mul(n,.00035f+.0005f*sine(t*PI)));
                Vec d=mul(vec(cosine(a),-sine(a),0),.00008f+.00026f*sine(t*PI));
                strip(r,pair,i,sample(r,sub(q,d),n,0,v),sample(r,add(q,d),n,.01f,v),color,HAIR_FIBER);
            }
        }
    }
    if(!longHair){
        for(int k=-1;k<=1;k+=2)
            rod(r,vec(k*.065f,.019f,.15f),vec(k*.068f,.018f,.105f),.009f,.002f,hair,WOOD,8);
        return;
    }
    partedHair(r,hair,detail);
    // Layer curved, tapered locks from the temples to the nape. Each strip
    // has a rounded crest and a separate tip, following the head in motion.
    int locks=detail>1?63:26;
    for(int j=0;j<locks;j++){
        float a=1.51f+(2*PI-3.09f)*j/(locks-1);
        float wave=sine(7.12f*j),fall=.077f+.008f*wave+.005f*cosine(1.71f*j);
        float len=.171f+.019f*cosine(a);
        Vertex previous[5];
        for(int i=0;i<=13;i++){
            float t=i/13.f;
            float sweep=(PI-a)/1.7f;
            float angle=a+.058f*sine(8*t+a*4)+sweep*(.37f*mound(0,t-.27f,1,.28f)-.24f*t*t);
            float radius=.074f+.006f*sine(PI*t)+.004f*sine(9*t+j)+.003f*wave+.012f*t*t;
            float width=.105f*clamp((1-t)*3.8f,.03f,1);
            Vertex corner={0},left={0};
            for(int m=0;m<5;m++){
                float f=(m-2)*.5f,b=angle+f*width;
                float dx=sine(b),dy=cosine(b);
                float h=radius+.004f*(1-f*f);
                Vec p=vec(dx*h,dy*(h+.015f)-.017f+.009f*t*t,len-(len+fall)*t-.007f*f*f);
                Vec n=vec(dx+.42f*f*dy,dy-.42f*f*dx,.2f-.34f*t);
                Vertex v=sample(r,p,n,f*.055f+.013f*sine(4*t),t*.45f);
                if(i&&m){
                    U32 tint=mixColor(hair,0xae7053,8+((j*5+3*m)%9)*(r->shape->hair?2:4));
                    emit(r,corner,previous[m],v,tint,HAIR_FIBER);emit(r,corner,v,left,tint,HAIR_FIBER);
                }
                if(i)corner=previous[m];
                previous[m]=v;left=v;
            }
        }
    }
}
static void earMesh(Rig *r,float k,U32 skin,int detail){
    if(r->makeup&&r->makeup->map[SIDE_REF].pixels){
        // The root is flush against the temporal bone. Tilt the bowl so
        // its posterior rim is visible from the front. The curled helix
        // returns under itself, merging into a fleshy lobe at its base.
        static const float radius[]={0,.19f,.36f,.49f,.61f,.72f,.80f,.89f,.96f,1,.96f,.935f};
        static const float relief[]={2.2f,2.4f,4.1f,6.4f,5.3f,4.7f,6.4f,8.7f,8.4f,6.5f,3.2f,-6.f};
        int points=detail==2?40:detail?20:12;
        float grow=clamp(r->makeup->length/109.f,.96f,1.06f);
        Vertex prior[41];
        for(int i=0;i<COUNT(radius);i++){
            Vertex last={0},prev={0};
            for(int j=0;j<=points;j++){
                float a=2*PI*j/points,c=cosine(a),s=sine(a);
                float u=c*radius[i],v=s*radius[i],lobe=eased((-v-.46f)*2.3f);
                float z=.0955f+.0275f*v*grow;
                float y=-.019f+(.0155f*u*(1+.13f*v)-.0058f*v)*grow;
                Section skull=headSection(r,z,!r->makeup->cropped);
                float surface=skull.width*root(clamp(1-sq((y-skull.front)/skull.depth),0,1));
                float rise=relief[i]-6.7f*u+1.25f*v;
                float bulb=1.3f+11.f*root(clamp(1.f-v*v,0,1))-4.f*u;
                rise+=(bulb-rise)*lobe;
                rise+=2.8f*mound(u-.55f,v+.12f,.34f,.25f);
                rise+=1.8f*mound(u+.56f,v-.75f,.7f,.8f);
                if(i==COUNT(radius)-2)rise-=2*lobe;
                if(i==COUNT(radius)-1)rise=-6;
                float x=surface+.001f*grow*rise;
                float curl=i>=9?1.3f:i==8?.48f:i==7?-.35f:0;
                Vec normal=vec(k,c*curl+.43f,s*curl-.16f);
                Vertex current=sample(r,vec(k*x,y,z),normal,rise,u);
                current.bounce=v;
                // Thin helix and thicker bowl/lobule follow the same pose.
                current.sheen=eased((radius[i]-.42f)*1.98f)*(1-.63f*lobe);
                if(i&&j){
                    emit(r,last,prior[j],current,skin,EAR_MAP);
                    emit(r,last,current,prev,skin,EAR_MAP);
                }
                if(i)last=prior[j];
                prior[j]=current;prev=current;
            }
        }
        return;
    }
    int n=detail==2?24:12;
    // A pinna with a curled outer rim, tilted bowl, inner fold and lobe.
    static const float radius[]={0,.29f,.48f,.66f,.83f,1,.91f};
    static const float rise[]={.069f,.07f,.074f,.072f,.077f,.074f,.060f};
    Vertex ring[25];
    for(int i=0;i<COUNT(radius);i++){
        Vertex last={0},prev={0};
        for(int j=0;j<=n;j++){
            float a=2*PI*j/n,c=cosine(a),s=sine(a),v=radius[i];
            float z=.101f+.027f*s*v;
            float y=-.003f+.015f*c*v*(1+.19f*s)-.006f*s*v;
            float x=rise[i]-.005f*c*v+.002f*s*v;
            float rim=i>=5?1.2f:i==4?.3f:i==3?-.4f:.2f;
            Vec normal=vec(k,c*rim+.2f,s*rim-.18f);
            if(r->makeup){
                y-=.019f;
                float grow=clamp(r->makeup->length/109.f,.95f,1.08f);
                z=.101f+(z-.101f)*grow;
                x+=(grow-1)*.047f*v;
                // Keep the ear bowl outside the skull even on a broad head.
                // Only the last return ring is allowed to dip into the skin.
                if(i<COUNT(radius)-1){
                    Section skull=headSection(r,z,1);
                    float surface=skull.width*root(clamp(1-sq((y-skull.front)/skull.depth),0,1));
                    float clearance=surface+.001f+(i==4?.0025f:0);
                    if(x<clearance)x=clearance;
                }
            }
            Vertex current=sample(r,vec(k*x,y,z),normal,c*v*.2f,s*v*.2f);
            if(i&&j){
                U32 tint=mixColor(skin,0x7c3825,i<3?104:i==4?42:8)|SKIN;
                emit(r,last,ring[j],current,tint,PORE);
                emit(r,last,current,prev,tint,PORE);
            }
            if(i)last=ring[j];
            prev=ring[j]=current;
        }
    }
    if(detail==2&&!r->makeup){
        oval(r,vec(k*.072f,.003f,.096f),vec(.003f,.004f,.005f),skin,SOLID,8,5);
        oval(r,vec(k*.071f,-.002f,.079f),vec(.004f,.007f,.007f),skin,SOLID,8,5);
    }
}
Features headFeatures(const Rig *r){
    Features base=*r->features;
    if(!base.eyeZ)base.eyeZ=111;
    if(!base.lid)base.lid=9;
    if(!base.brow)base.brow=16;
    if(!base.noseZ)base.noseZ=76;
    if(!base.wing)base.wing=17;
    if(!base.lipZ)base.lipZ=43;
    if(!base.mouth)base.mouth=25;
    if(!base.lip)base.lip=12;
    if(r->makeup&&r->makeup->trace.rows){
        base.noseZ=(int)(r->makeup->nose+.5f);
        base.lipZ=(int)(r->makeup->mouth+.5f);
    }
    return base;
}
void faceDetails(Rig *r,int longHair,int detail,U32 skin,U32 hair,float opening){
    Features base=headFeatures(r);
    const Features *saved=r->features;
    r->features=&base;
    if(r->makeup){
        FacialFrame frame;
        prepareHead(r,longHair,&frame);
        fittedMesh(r,longHair,detail,opening,-1);
        r->face=NULL;
    }
    else headMesh(r,longHair,skin,detail);
    for(int side=-1;side<=1;side+=2){
        float k=(float)side;
        earMesh(r,k,skin,detail);
        if(!detail||r->makeup)continue;
        eyeMesh(r,k,longHair,skin,hair,opening);
        // Inset the nostril along the nasal surface so that it cannot float
        // past the silhouette when the head rotates.
        Vertex rim[2];
        for(int j=0;j<=10;j++){
            float t=j*.2f-1,x=k*(base.wing*.00055f+t*.0034f);
            float z=base.noseZ*.001f-.0072f+.0007f*t,h=.00115f*(1-t*t);
            Vec n=vec(.1f*k,.6f,-.55f);
            strip(r,rim,j,sample(r,onFace(r,x,z+h,.00055f,longHair),n,t,0),
                sample(r,onFace(r,x,z-h,.00055f,longHair),n,t,0),0x502e24,SOLID);
        }
    }
    if(detail&&!r->makeup)lips(r,longHair);
    hairMesh(r,longHair,detail,hair);
    r->features=saved;
}
