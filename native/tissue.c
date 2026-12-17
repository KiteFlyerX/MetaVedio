#include "oral.h"

// FacePoint stores rest space in mm and posed space in metres. Use the
// original tangents for each sample, never a neighbour already corrected.
static float smooth(float v){
    v=clamp(v,0,1);
    return v*v*(3-2*v);
}
static float pad(float x,float z,float w,float h){
    return smooth(1-x*x/(w*w)-z*z/(h*h));
}
// The fascia transmits most of the shortening tangentially. Measure the
// fibre in 3-D, then attenuate its normal component at the skin so that
// a deep attachment cannot drag the corner through the dental arch.
static FaceLine fibre(Vec origin,Vec insert,float radius,float effort,float strain,float limit){
    Vec path=sub(origin,insert);
    float length=root(dot(path,path));
    float travel=effort*clamp(length*strain,0,limit);
    return (FaceLine){origin,insert,unit(path),length,travel,radius};
}
void attachLines(FaceSide *s,Vec corner,Vec lip,Vec maxilla,const Expression *e){
    float k=corner.x>0?1.f:-1.f;
    const Muscles *m=e->muscle+(corner.x>0);
    Vec zygoma=add(s->malar,vec(6*k,4,-4));
    Vec angle=mul(jawPoint(e,mul(s->angle,.001f)),1000);
    Vec fascia=mixV(angle,s->malar,.35f);
    fascia.x+=8*k;fascia.y+=13;
    Vec base=add(s->angle,vec(-7*k,19,-6));
    base=mul(jawPoint(e,mul(base,.001f)),1000);
    s->line[SMILE_LINE]=fibre(zygoma,corner,17,m->zygomatic,.118f,5.7f);
    s->line[WIDEN_LINE]=fibre(fascia,corner,14,m->risorius,.082f,3.9f);
    s->line[LOWER_LINE]=fibre(base,corner,14,m->depressor,.103f,5.6f);
    s->line[LIFT_LINE]=fibre(maxilla,lip,11,m->levator,.059f,2.24f);
}
static float padWeight(Vec q,Vec centre,float w,float h){
    return pad(q.x-centre.x,q.z-centre.z,w,h)*smooth((q.y-centre.y+32)/24);
}
float fatDepth(const FaceSide *s,Vec q){
    return s->highDepth*padWeight(q,s->highPad,25,24)
        +s->lowDepth*padWeight(q,s->lowPad,21,26);
}
Vec musclePull(const FaceSide *s,Vec q){
    Vec motion={0};
    for(int j=0;j<FACE_LINES;j++){
        const FaceLine *f=s->line+j;
        if(!f->travel||f->length<.01f)continue;
        Vec delta=sub(q,f->insertion);
        float along=dot(delta,f->axis);
        float u=along/(along>0?clamp(.97f*f->length,16,45):1.2f*f->radius);
        Vec normal=sub(delta,mul(f->axis,along));
        float distance=normal.x*normal.x+.17f*normal.y*normal.y+normal.z*normal.z;
        float w=smooth(1-u*u-distance/(f->radius*f->radius));
        float t=clamp(along/f->length,0,1);
        // A shortening fibre thickens at the belly, not at either tendon.
        float stretch=1-f->travel/f->length;
        float bulge=(1/root(stretch)-1)*f->radius*4*t*(1-t);
        Vec v=mul(f->axis,f->travel);
        v.y=.18f*v.y+bulge;
        motion=add(motion,mul(v,w));
    }
    return motion;
}
// Advect each compartment with its deep support. The lid, jaw and lip
// keep independent boundary conditions at their contact lines.
static Vec slide(const FaceSide *s,Vec q,const Muscles *m,const Expression *e){
    float high=padWeight(q,s->highPad,28,26)*s->highDepth*.20f;
    float low=padWeight(q,s->lowPad,22,26)*s->lowDepth*.25f;
    float lag=e->cheekLoad-e->jaw;
    float side=q.x>0?1.f:-1.f;
    float squeeze=m->cheek+.12f*m->orbital;
    return vec(side*(low*(.64f*m->cheek-.72f*m->lipRing)-.34f*high*squeeze),
        high*(1.50f*squeeze-.37f*e->cheekLoad)+low*(.59f*m->cheek-.72f*e->cheekLoad),
        high*(2.38f*squeeze-.34f*m->depressor)+low*(.75f*m->cheek-.86f*lag));
}
Vec movePad(const FacialFrame *face,Vec q,const Features *f,const Expression *e){
    float lip=q.z-f->lipZ,x=q.x>0?q.x:-q.x;
    if(x>72||q.y<=21||q.z>=f->eyeZ-14||q.z<=2)return vec(0,0,0);
    float range=smooth((f->eyeZ-q.z-14)/16)*smooth((q.z-2)/14);
    float slip=range*smooth((q.y-21)/18)*smooth(x/13)*smooth((lip*lip-1)/49);
    slip*=1-pad(x,lip,f->mouth+5.f,14);
    Vec motion=slide(face->side+(q.x>0),q,e->muscle+(q.x>0),e);
    return mul(motion,slip);
}
// For a small patch, A0*h0 = A1*h1. The support under the patch follows
// the mandible at the chin and the cranium at the cheekbone. A limited
// step towards h1 leaves room for the actual muscle to move beneath it.
static Vec restore(Vec restU,Vec restV,Vec u,Vec v,Vec displacement,float thickness){
    Vec n0=cross(restV,restU),n1=cross(v,u);
    float a=dot(n0,n0),b=dot(n1,n1);
    if(a<.000001f||b<.000001f||dot(n0,n1)<=0)return vec(0,0,0);
    Vec normal=mul(n1,1/root(b));
    float target=thickness*clamp(root(a/b)-1,-.24f,.24f);
    float depth=dot(displacement,normal);
    float delta=target-.54f*depth;
    // Limit the correction continuously at extreme expressions.
    return mul(normal,delta/root(1+delta*delta*.55f));
}
void conserveCheek(FacePoint *dst,const FacePoint *ring,const FacePoint *lo,
    const FacePoint *hi,int sides,const Features *f,const Expression *e,const FacialFrame *face){
    memcpy(dst,ring,(sides+1)*sizeof *dst);
    float z=ring[0].neutral.z;
    float range=smooth((f->eyeZ-z-14)/16)*smooth((z-2)/14);
    if(range<=0||lo==ring||hi==ring)return;
    float lip=z-f->lipZ;
    float jaw=smooth((-lip-2)/21);
    for(int i=1;i<sides;i++){
        Vec q=ring[i].neutral;
        float x=q.x<0?-q.x:q.x;
        if(q.y<21||x>64)continue;
        const FaceSide *s=face->side+(q.x>0);
        float cheek=padWeight(q,s->highPad,30,33);
        float lower=padWeight(q,s->lowPad,27,34);
        float chin=pad(x,z-face->chin.z,29,16);
        float mask=clamp(cheek+lower+chin,0,1)*range*smooth((q.y-21)/18);
        // The two split rings must keep identical commissures. Fade
        // well before either edge, including the one-sided derivatives.
        mask*=smooth((lip*lip-4)/80);
        mask*=1-pad(x,lip,f->mouth+11.f,17);
        if(mask<=0)continue;
        Vec rest=mul(q,.001f);
        Vec support=mixV(rest,jawPoint(e,rest),jaw);
        Vec shift=mul(sub(ring[i].posed,support),1000);
        Vec du=sub(ring[i+1].neutral,ring[i-1].neutral);
        Vec dv=sub(hi[i].neutral,lo[i].neutral);
        Vec u=mul(sub(ring[i+1].posed,ring[i-1].posed),1000);
        Vec v=mul(sub(hi[i].posed,lo[i].posed),1000);
        float thickness=2.7f+fatDepth(s,q);
        Vec delta=restore(du,dv,u,v,shift,thickness);
        dst[i].posed=add(ring[i].posed,mul(delta,.00068f*mask));
    }
}
BOOL tissueTest(void){
    Vec u=vec(1,0,0),v=vec(0,0,1),zero=vec(0,0,0);
    Vec neutral=restore(u,v,u,v,zero,6);
    Vec rigid=restore(u,v,vec(.8f,.6f,0),v,zero,6);
    if(dot(neutral,neutral)||dot(rigid,rigid)>.000001f)return FALSE;
    for(int j=-3;j<=3;j++)if(j){
        float scale=1+.05f*j;
        Vec delta=restore(u,v,mul(u,scale),v,zero,6);
        float before=6*(scale-1),after=scale*(6+delta.y)-6;
        if(delta.y*j>=0||after*after>=before*before*.09f)return FALSE;
    }
    Vec bulge=restore(u,v,u,v,vec(0,2,0),6);
    Vec flat=restore(u,v,zero,v,zero,6);
    return bulge.y<-.5f&&bulge.y>-1.4f&&!dot(flat,flat);
}
