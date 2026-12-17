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
    const FacePoint *hi,int sides,const Features *f,const Expression *e){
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
        float cheek=pad(x-34,z-f->eyeZ+37,28,33);
        float lower=pad(x-33,lip-4,25,34);
        float chin=pad(x,lip+19,29,16);
        float mask=clamp(cheek+lower+chin,0,1)*range*smooth((q.y-21)/18);
        // The two split rings must keep identical commissures. Fade
        // well before either edge, including the one-sided derivatives.
        mask*=smooth((lip*lip-4)/80);
        mask*=1-pad(x,lip,f->mouth+11.f,17);
        if(mask<=0)continue;
        Vec rest=mul(q,.001f);
        Vec support=mixV(rest,jawPoint(e,rest),jaw*smooth((61-x)/27));
        Vec shift=mul(sub(ring[i].posed,support),1000);
        Vec du=sub(ring[i+1].neutral,ring[i-1].neutral);
        Vec dv=sub(hi[i].neutral,lo[i].neutral);
        Vec u=mul(sub(ring[i+1].posed,ring[i-1].posed),1000);
        Vec v=mul(sub(hi[i].posed,lo[i].posed),1000);
        float thickness=3.2f+3.6f*cheek+1.7f*lower;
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
