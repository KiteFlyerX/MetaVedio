#include "oral.h"

// Two material layers between three independently moving sheets. Bone
// is kinematic, the fascial sheet slides, the cutaneous sheet follows
// the expression. Six tetrahedra per cell share a consistent diagonal.
enum { SHEETS=3, NODES=SHEETS*PAD_N };
typedef struct {Vec rest,goal,p;float mobility;} Node;
static float ease(float t){t=clamp(t,0,1);return t*t*(3-2*t);}
static float magnitude(float t){return t<0?-t:t;}
static float sq(float t){return t*t;}
static float volume6(Vec a,Vec b,Vec c,Vec d){
    return dot(sub(b,a),cross(sub(c,a),sub(d,a)));
}
// Project the gradient of signed volume. Both sides use the same cell
// ordering, hence opposite signs. Do not take an absolute value of the
// constraint or inverted elements would have a second equilibrium.
static float projectCell(Node *a,Node *b,Node *c,Node *d,float relaxation){
    float rest=volume6(a->rest,b->rest,c->rest,d->rest);
    if(magnitude(rest)<2)return 0;
    Vec u=sub(b->p,a->p),v=sub(c->p,a->p),w=sub(d->p,a->p);
    Vec gb=cross(v,w),gc=cross(w,u),gd=cross(u,v);
    Vec ga=mul(add(gb,add(gc,gd)),-1);
    float residual=dot(u,gb)-rest;
    float norm=a->mobility*dot(ga,ga)+b->mobility*dot(gb,gb)+
        c->mobility*dot(gc,gc)+d->mobility*dot(gd,gd);
    if(relaxation&&norm>.001f){
        float gain=-relaxation*residual/(norm+22);
        // Bound the maximum step of a free vertex in a collapsed cell.
        float maxGain=.46f/root(norm);
        gain=clamp(gain,-maxGain,maxGain);
        a->p=add(a->p,mul(ga,gain*a->mobility));
        b->p=add(b->p,mul(gb,gain*b->mobility));
        c->p=add(c->p,mul(gc,gain*c->mobility));
        d->p=add(d->p,mul(gd,gain*d->mobility));
    }
    return magnitude(residual/rest);
}
static float sweep(Node *nodes,int pass,float strength){
    static const int rim[]={1,1+PAD_U,PAD_U,PAD_U+PAD_N,PAD_N,PAD_N+1,1};
    float error=0;
    int step=pass&1?-1:1;
    for(int k=0;k<2;k++)for(int v=0;v<PAD_V-1;v++)for(int u=0;u<PAD_U-1;u++){
        int base=k*PAD_N+v*PAD_U+u;
        Node *a=nodes+(step<0?NODES-1-base:base);
        for(int i=0;i<6;i++)
            error+=projectCell(a,a+step*rim[i],a+step*rim[i+1],a+step*(PAD_N+PAD_U+1),strength);
    }
    return error/(12*(PAD_V-1)*(PAD_U-1));
}
static void relax(Node *n){
    for(int pass=0;pass<12;pass++){
        if(pass)for(int i=PAD_N;i<NODES;i++){
            float stiffness=i<2*PAD_N?.018f:.038f;
            n[i].p=mixV(n[i].p,n[i].goal,stiffness);
        }
        sweep(n,pass,.86f);
    }
}
static int indexAt(int x,int z){return z*PAD_U+x;}
static Vec tangent(const Vec *surface,int x,int z,int axis){
    int i=indexAt(x,z);
    if(axis)return sub(surface[i+(z<PAD_V-1?PAD_U:0)],surface[i-(z?PAD_U:0)]);
    return sub(surface[i+(x<PAD_U-1)],surface[i-(x>0)]);
}
static float area(const Vec *surface,int x,int z){
    Vec normal=cross(tangent(surface,x,z,0),tangent(surface,x,z,1));
    return root(dot(normal,normal));
}
void solvePad(CheekField *out,int side,const FacialFrame *face,const Expression *e,
              const Features *f,const Vec *rest,const Vec *posed){
    const FaceSide *p=face->side+side;
    const CranialSide *bone=face->bone.side+side;
    static Node nodes[NODES];
    float sign=side?1.f:-1.f;
    for(int z=0;z<PAD_V;z++)for(int x=0;x<PAD_U;x++){
        int i=indexAt(x,z);
        Vec q=rest[i];
        float lateral=ease((sign*q.x-15)/36);
        float jaw=ease((bone->maxilla.z-q.z)/clamp(bone->maxilla.z-bone->body.z,22,80));
        Vec fixed=mixV(bone->maxilla,p->malar,lateral);
        Vec moving=mixV(bone->body,p->angle,lateral);
        Vec support=mixV(fixed,moving,jaw);
        // Tissue depth is a bounded estimate from this actor's malar
        // prominence, mandibular body and two fitted fat compartments.
        Vec slope=tangent(rest,x,z,0);
        Vec n=unit(vec(sign*clamp(-slope.y,-2,10),clamp(sign*slope.x,6,14),0));
        float fat=fatDepth(p,q);
        float depth=clamp(4.8f+.74f*fat+.19f*clamp(dot(sub(q,support),n),0,22),5,15);
        Vec base=sub(q,mul(n,depth));
        Vec under=mixV(base,q,clamp(.37f+.024f*fat,.37f,.62f));
        Vec rotation=mul(sub(mul(jawPoint(e,mul(base,.001f)),1000),base),jaw);
        Vec skin=sub(posed[i],q);
        Vec shear=sub(skin,rotation);
        float slip=clamp(.64f-.026f*fat,.36f,.64f);
        Vec glide=add(rotation,mul(sub(shear,mul(n,dot(shear,n))),slip));
        glide=add(glide,mul(n,.49f*dot(shear,n)));
        Vec deep=add(base,rotation),fascia=add(under,glide);
        nodes[i]=(Node){base,deep,deep,0};
        nodes[PAD_N+i]=(Node){under,fascia,fascia,1};
        nodes[2*PAD_N+i]=(Node){q,posed[i],posed[i],.38f};
    }
    relax(nodes);
    PadResponse *dst=out->sample[side];
    for(int z=0;z<PAD_V;z++)for(int x=0;x<PAD_U;x++){
        int i=indexAt(x,z);
        Vec q=rest[i],d=sub(nodes[2*PAD_N+i].p,posed[i]);
        float rim=ease(x*.6f)*ease((PAD_U-1-x)*.6f)*ease(z*.7f)*ease((PAD_V-1-z)*.7f);
        float free=rim*ease((q.y-23)/20)*ease((f->eyeZ-q.z-12)/11);
        // Pin both lip margins and the nasal midline. Near the outside
        // of a narrow jaw several samples can land on the silhouette.
        free*=ease((sign*q.x-f->mouth+sq((q.z-f->lipZ)/5)-2)/10);
        float weight=free*face->bone.confidence;
        dst[i].offset=mul(d,.85f*weight/root(1+dot(d,d)*.60f));
        float before=area(rest,x,z),after=area(posed,x,z);
        dst[i].compression=before>5?weight*clamp(1-after/before,-.22f,.22f):0;
    }
}
static PadResponse blend(PadResponse a,PadResponse b,float t){
    return (PadResponse){mixV(a.offset,b.offset,t),a.compression+t*(b.compression-a.compression)};
}
PadResponse samplePad(const CheekField *field,float x,float z){
    float u=(magnitude(x)-12)/6,v=(z-15)*field->rowsPerMM;
    if(u<=0||u>=PAD_U-1||v<=0||v>=PAD_V-1)return (PadResponse){0};
    const PadResponse *p=field->sample[x>0]+indexAt((int)u,(int)v);
    u-=(int)u;v-=(int)v;
    return blend(blend(p[0],p[1],u),blend(p[PAD_U],p[PAD_U+1],u),v);
}

// The synthetic column has a fixed bone sheet, 15% normal compression
// and simultaneous shear. Reverse the lateral axis to cover both cheeks.
BOOL cheekVolumeTest(void){
    static Node n[NODES];
    float initial=0,last=0;
    for(int sign=-1;sign<=1;sign+=2){
        for(int k=0;k<SHEETS;k++)for(int j=0;j<PAD_V;j++)for(int i=0;i<PAD_U;i++){
            Vec q=vec(sign*6.f*i,4.f*k,7.f*j);
            Vec p=vec(q.x+1.4f*k,.85f*q.y,q.z);
            n[k*PAD_N+indexAt(i,j)]=(Node){q,p,p,k==0?0:k==1?1:.38f};
        }
        initial=sweep(n,0,0);
        relax(n);
        last=sweep(n,0,0);
        if(magnitude(initial-.15f)>.0001f||last>=.06f)return FALSE;
        for(int i=0;i<PAD_N;i++)if(dot(sub(n[i].p,n[i].rest),sub(n[i].p,n[i].rest)))return FALSE;
        for(int i=0;i<NODES;i++)n[i].p=n[i].goal=add(n[i].rest,vec(3,-4,7));
        relax(n);
        if(sweep(n,0,0)>.00001f)return FALSE;
    }
    static CheekField field;field.rowsPerMM=.125f;
    field.sample[1][indexAt(4,5)]=(PadResponse){{1,0,0},.16f};
    if(samplePad(&field,36,55).offset.x!=1||samplePad(&field,-36,55).offset.x||
        samplePad(&field,60,55).offset.x||magnitude(samplePad(&field,39,55).compression-.08f)>.0001f)return FALSE;
    WCHAR msg[120];
    wsprintfW(msg,L"Cheek: %d tetrahedra per side, mean volume error %d to %d ppm, locked base PASS\r\n",
        12*(PAD_U-1)*(PAD_V-1),(int)(initial*1000000+.5f),(int)(last*1000000+.5f));
    logLine(msg);return TRUE;
}
