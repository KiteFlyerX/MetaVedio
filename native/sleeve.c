#include "anatomy.h"
#include "soft.h"

// Continuous garment in material coordinates. Station zero is the shoulder
// centre. Distances follow the upper arm and forearm in the rest pose.
typedef struct { float at,across,deep; } Cut;
static const Cut pattern[]={
    {-.067f,.003f,.004f},{-.062f,.025f,.032f},{-.048f,.043f,.051f},
    {-.024f,.056f,.064f},{.009f,.062f,.070f},{.052f,.061f,.068f},
    {.096f,.055f,.063f},{.164f,.051f,.060f},{.226f,.048f,.055f},
    {.265f,.047f,.050f},{.316f,.050f,.054f},{.369f,.049f,.051f},
    {.426f,.047f,.050f},{.500f,.041f,.045f},{.544f,.037f,.040f},
    {.551f,.039f,.042f},{.557f,.038f,.041f},{.581f,.036f,.038f},
    {.587f,.034f,.036f},{.587f,.023f,.024f}
};
typedef struct {
    Vec elbow,upper,lower,lateral;
    float rounding,side;
    const Shoulder *joint;
    const Fabric *panel;
} Sleeve;
typedef struct {Vec centre,x,y;float s,w,d;} Ring;
static float bell(float d,float span){
    float u=d/span;
    float t=clamp(1-u*u,0,1);
    return t*t;
}
static Sleeve sleeveFrame(Vec socket,Vec elbow,Vec wrist,float side,const Shoulder *joint){
    Vec upper=unit(sub(elbow,socket)),lower=unit(sub(wrist,elbow));
    // Use the plane of flexion, never the sign of the vertical axis.
    // The frame thus survives the wrist rising above the elbow.
    Vec plane=cross(upper,lower);
    plane=mul(plane,clamp(plane.x*5,-1,1));
    float bend=clamp(1-dot(upper,lower),0,1.8f);
    Vec lateral=unit(add(plane,vec(.55f,0,0)));
    return (Sleeve){elbow,upper,lower,lateral,.048f+.066f*bend,side,joint};
}
static Ring station(const Sleeve *s,Cut cut){
    // Quadratic arc tangent to both shafts. Increase bend radius with
    // flexion to keep the concave surface from folding through itself.
    float d=cut.at-.316f,h=s->rounding;
    float u=clamp(.5f+.5f*d/h,0,1);
    Vec centre=add(s->elbow,mul(s->upper,d));
    centre=add(centre,mul(sub(s->lower,s->upper),d<h?h*u*u:d));
    Vec dir=unit(mixV(s->upper,s->lower,u));
    Vec y=unit(cross(s->lateral,dir)),x=cross(dir,y);
    return (Ring){centre,x,y,cut.at,cut.across,cut.deep};
}
// Signed longitudinal strain. The outside of the elbow lengthens as the
// inside shortens; the shoulder crest slides toward the raised humerus.
static Vec skinEnvelope(const Sleeve *s,const Ring *r,float c,float d,float *strain){
    const Shoulder *q=s->joint;
    float t=r->s/.316f;
    float outer=s->side*c;
    float bend=q->compression;
    float coverage=clamp((t+.17f)*10,0,1)*clamp((.587f-r->s)*130,0,1);
    float clearance=coverage*.005f;
    float across=r->w-clearance,deep=r->d-clearance;
    // Skin follows the loaded deltoid and biceps. Preserve the elbow
    // crease when those bellies shorten; the cloth rests on this envelope.
    float cap=deltoidScale(q,t,d)-1;
    float bicep=bell(t-.56f+.05f*bend,.32f)*bend;
    across*=1+cap*(.73f+.25f*outer)+.045f*bicep;
    deep*=1+cap*.77f+(.049f+.082f*d)*bicep;
    float crease=bell(t-1,.34f);
    float inside=clamp(.53f+.52f*d,0,1);
    deep*=1-.26f*bend*crease*inside;
    *strain=-.22f*bend*d*crease+.09f*q->flexion*bell(t-.22f,.46f)*outer;
    float transverse=1-.33f*(*strain);
    Vec normal=add(mul(r->x,c*across),mul(r->y,d*deep));
    Vec slide=mul(cross(r->y,r->x),coverage*(.0035f*q->activation*bell(t-.16f,.38f)
        -.004f*bend*d*bell(t-.88f,.33f)));
    return add(add(r->centre,slide),mul(normal,q->width*transverse));
}
static Vec sleeveVertex(const Sleeve *s,const Ring *r,float c,float d,int folds){
    const Shoulder *q=s->joint;
    float t=r->s/.316f,outer=s->side*c,bend=q->compression;
    float inside=clamp(.53f+.52f*d,0,1);
    float strain;
    Vec skin=skinEnvelope(s,r,c,d,&strain);
    float ease=0;
    Swatch h={0,0,.005f};
    if(s->panel){
        h=clothAt(s->panel,c,d,r->s/.587f);
        Vec normal=add(mul(r->x,c),mul(r->y,d));
        Vec tangent=add(mul(r->x,-d),mul(r->y,c));
        Vec movement=add(mul(normal,h.skin*q->width),mul(tangent,h.skew));
        skin=add(skin,add(movement,mul(cross(r->y,r->x),h.slide+h.carry)));
    }
    if(folds){
        // Shortening is concentrated on the inside of the joint. The
        // fold crests wrap obliquely and fade on the stretched outside.
        float ruck=bell(t-1,.48f)*(.15f+.85f*inside)*clamp(1-strain*2,.45f,1.2f);
        float angle=t+.054f*outer-.038f*d+.026f*q->lag+3*h.carry;
        float first=sine(31*angle+1.8f*d);
        float second=sine(47*angle-2.8f*outer);
        ease+=ruck*(.0016f+.0059f*bend)*(.78f*first+.37f*second);
        float toSeam=bell(t-.32f,.39f)*clamp(.51f-.46f*outer,0,1);
        ease+=toSeam*q->activation*.0047f*sine(26*t+3*d+1.8f*outer+q->lag);
        ease+=bell(t-1.60f,.14f)*.0026f*sine(43*t-2*outer+d);
        // Slightly fuller back and inside seam; both travel with the cloth.
        ease+=.0013f*bell(d+.29f,.15f)*clamp(-outer,0,1);
        ease*=clamp((t+.04f)*8,0,1)*clamp((1.75f-t)*15,0,1);
    }
    // Keep the innermost valley outside the skin. Cuff and top close
    // towards the body where the pattern has no allowance.
    float coverage=clamp((t+.17f)*10,0,1)*clamp((.587f-r->s)*130,0,1);
    float gap=clamp(h.gap+ease-.004f*strain,.0012f,.016f)*coverage;
    if(q->indent&&d>0){
        // Broader soft tissue displacement under the heel of the hand.
        // Cloth gathers into a pair of ridges outside the contact patch.
        float along=r->s-.096f;
        float patch=bell(along,.093f)*bell(c,.91f);
        float rim=bell(along+.055f,.024f)+bell(along-.065f,.023f);
        skin=sub(skin,mul(r->y,.67f*q->indent*patch));
        gap+=q->indent*(.30f*rim*bell(c,.92f)-.33f*patch)/q->width;
    }
    return add(skin,mul(add(mul(r->x,c),mul(r->y,d)),gap*q->width));
}
// The same ring and azimuth are emitted at every detail level during
// a catch. The partner can recover this patch before either mesh is drawn.
ContactPatch sleevePatch(Rig *r,Vec socket,Vec elbow,Vec wrist,float side,const Shoulder *q){
    Sleeve s=sleeveFrame(socket,elbow,wrist,side,q);
    Ring mid=station(&s,pattern[6]);
    Vec point=sleeveVertex(&s,&mid,0,1,1);
    Vec up=unit(sub(world(r,socket),world(r,elbow)));
    Vec out=unit(sub(world(r,add(point,mid.y)),world(r,point)));
    return (ContactPatch){world(r,point),out,up};
}
BOOL sleeveTestCases(void){
    Shoulder q=shoulderAt(vec(0,0,0),1,1,1.335f,1.76f,1.23f);
    Sleeve s=sleeveFrame(vec(0,0,0),vec(0,.316f,0),vec(0,.276f,.268f),1,&q);
    float high=0,low=1;
    for(int i=0;i<COUNT(pattern)-3;i++){
        Ring ring=station(&s,pattern[i]);
        for(int j=0;j<24;j++){
            float c=cosine(j*PI/12),d=sine(j*PI/12),strain;
            Vec skin=skinEnvelope(&s,&ring,c,d,&strain);
            Vec cloth=sleeveVertex(&s,&ring,c,d,1);
            Vec outward=add(mul(ring.x,c),mul(ring.y,d));
            float gap=dot(sub(cloth,skin),outward);
            if(i>=3&&!(gap>=.00119f&&gap<.0161f))return FALSE;
            if(i==10&&j==6&&strain>-.14f)return FALSE;
            if(i==10&&j==18&&strain<.14f)return FALSE;
            if(i>7&&i<12){if(gap>high)high=gap;if(gap<low)low=gap;}
        }
    }
    return high-low>.004f;
}
enum { SIDES=24 };
void dressArm(Rig *r,Vec socket,Vec elbow,Vec wrist,float side,const Shoulder *q,U32 coat,U32 trim){
    Sleeve s=sleeveFrame(socket,elbow,wrist,side,q);
    Fabric *panel=NULL;
    if(r->load.kind){
        panel=allocate(sizeof *panel);
        solveFabric(panel,&r->load,SOFT_UPPER,side);
        s.panel=panel;
    }
    int sides=r->detail==2?SIDES:r->detail?16:10;
    if(q->indent)sides=SIDES;
    Vec ring[3][SIDES];
    Vertex row[SIDES+1];
    float distances[3];
    int index=0;
    for(int i=0;i<COUNT(pattern);i++){
        Cut a=pattern[i],b=pattern[minI(i+1,COUNT(pattern)-1)];
        float pitch=r->detail==2?.010f:.020f;
        int steps=r->detail?maxI(1,(int)((b.at-a.at)/pitch+.96f)):1;
        for(int k=0;k<steps;k++){
            float t=(float)k/steps;
            Cut cut={a.at+(b.at-a.at)*t,a.across+(b.across-a.across)*t,a.deep+(b.deep-a.deep)*t};
            Ring section=station(&s,cut);
            distances[index%3]=cut.at;
            for(int j=0;j<sides;j++){
                float angle=2*PI*j/sides;
                ring[index%3][j]=sleeveVertex(&s,&section,cosine(angle),sine(angle),r->detail||q->indent>0);
            }
            // The last row is an inward-facing cuff hem.
            int final=i==COUNT(pattern)-1;
            for(int n=index-1;n<=index-1+final;n++){
                if(n<0)continue;
                Vec *lo=ring[maxI(n-1,0)%3],*mid=ring[n%3],*hi=ring[minI(n+1,index)%3];
                float v=distances[n%3];
                U32 color=v>.551f?trim:coat;
                Vertex corner={0},prev={0};
                for(int j=0;j<=sides;j++){
                    int p=j%sides;
                    Vec along=sub(hi[p],lo[p]);
                    Vec around=sub(mid[(p+1)%sides],mid[(p+sides-1)%sides]);
                    Vertex next=sample(r,mid[p],cross(along,around),(float)j/sides,v*2);
                    if(n&&j){
                        emit(r,corner,row[j],next,color,CLOTH);
                        emit(r,corner,next,prev,color,CLOTH);
                    }
                    if(n)corner=row[j];
                    row[j]=prev=next;
                }
            }
            index++;
        }
    }
    release(panel);
}
