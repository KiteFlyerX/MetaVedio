#include "oral.h"

// A single grid in the neutral head frame spans both brows, nasolabial
// regions, cheeks and the chin. The bone is kinematic, the fascial sheet
// can slide and the outer sheet is driven by expression. All units are mm.
enum { SHEETS=3,NODES=SHEETS*PAD_N,MAX_CELLS=12*(PAD_U-1)*(PAD_V-1) };
typedef struct {Vec rest,goal,p;float mobility;} Node;
typedef struct {WORD a,b,c,d;float rest;} Element;
typedef struct {Node n[NODES];Element cells[MAX_CELLS];int count;} Lattice;
// As in the cervical bridge, the CPU builds one actor at a time. Rebuild
// the entire graph on each solve. No dependence on prior frames or LOD.
static Lattice work;
static float ease(float t){t=clamp(t,0,1);return t*t*(3-2*t);}
static float magnitude(float t){return t<0?-t:t;}
static float sq(float t){return t*t;}
static int indexAt(int x,int z){return z*PAD_U+x;}
static float volume6(Vec a,Vec b,Vec c,Vec d){
    return dot(sub(b,a),cross(sub(c,a),sub(d,a)));
}
static void topology(Lattice *l,const U8 *valid){
    static const int rim[]={1,1+PAD_U,PAD_U,PAD_U+PAD_N,PAD_N,PAD_N+1,1};
    Node *n=l->n;
    l->count=0;
    for(int z=0;z<PAD_V-1;z++)for(int x=0;x<PAD_U-1;x++){
        int j=indexAt(x,z);
        // A complete column is needed at every corner. Never connect
        // the two banks of a mouth or eye opening through the volume.
        if(valid&&(!valid[j]||!valid[j+1]||!valid[j+PAD_U]||!valid[j+PAD_U+1]))continue;
        for(int k=0;k<2;k++){
            int a=j+k*PAD_N,d=a+PAD_N+PAD_U+1;
            for(int t=0;t<6;t++){
                int b=a+rim[t],c=a+rim[t+1];
                float v=volume6(n[a].rest,n[b].rest,n[c].rest,n[d].rest);
                // A duplicated sample on the silhouette has no volume.
                if(magnitude(v)<2)continue;
                l->cells[l->count++]=(Element){(WORD)a,(WORD)b,(WORD)c,(WORD)d,v};
            }
        }
    }
}
// Project signed volume. Inversion must not give a second equilibrium.
// Alternate the traversal of the very same elements, even at cutouts.
static void project(Node *n,const Element *cell){
    Node *a=n+cell->a,*b=n+cell->b,*c=n+cell->c,*d=n+cell->d;
    Vec u=sub(b->p,a->p),v=sub(c->p,a->p),w=sub(d->p,a->p);
    Vec gb=cross(v,w),gc=cross(w,u),gd=cross(u,v);
    Vec ga=mul(add(gb,add(gc,gd)),-1);
    float residual=dot(u,gb)-cell->rest;
    float norm=a->mobility*dot(ga,ga)+b->mobility*dot(gb,gb)+
        c->mobility*dot(gc,gc)+d->mobility*dot(gd,gd);
    float gain=-.86f*residual/(norm+22);
    if(gain*gain*norm>.46f*.46f)gain=(gain<0?-.46f:.46f)/root(norm);
    a->p=add(a->p,mul(ga,gain*a->mobility));
    b->p=add(b->p,mul(gb,gain*b->mobility));
    c->p=add(c->p,mul(gc,gain*c->mobility));
    d->p=add(d->p,mul(gd,gain*d->mobility));
}
static void relax(Lattice *l){
    Node *n=l->n;
    // Initialize thickness along each travelling bone-to-skin column.
    // This handles uniform compression across large areas without having
    // to propagate a correction inwards from the edges for many sweeps.
    for(int i=0;i<PAD_N;i++){
        Node *a=n+i,*f=a+PAD_N,*s=f+PAD_N;
        Vec axis=unit(sub(s->rest,a->rest));
        float loss=dot(axis,sub(sub(s->rest,a->rest),sub(s->p,a->p)));
        Vec lift=mul(axis,clamp(.62f*loss,-.85f,.85f));
        s->p=add(s->p,lift);
        f->p=add(f->p,mul(lift,.5f));
    }
    for(int pass=0;pass<8;pass++){
        if(pass)for(int i=PAD_N;i<NODES;i++){
            float stiffness=i<2*PAD_N?.018f:.038f;
            n[i].p=mixV(n[i].p,n[i].goal,stiffness);
        }
        for(int k=0;k<l->count;k++)
            project(n,l->cells+(pass&1?l->count-1-k:k));
    }
}
static Vec tangent(const Vec *surface,int x,int z,int axis){
    int i=indexAt(x,z);
    if(axis)return sub(surface[i+(z<PAD_V-1?PAD_U:0)],surface[i-(z?PAD_U:0)]);
    return sub(surface[i+(x<PAD_U-1)],surface[i-(x>0)]);
}
static float area(const Vec *surface,int x,int z){
    Vec normal=cross(tangent(surface,x,z,0),tangent(surface,x,z,1));
    return root(dot(normal,normal));
}
// A fitted skin thickness prior, not a measurement of the skull. The
// upper and lower lips have separate rigid supports. Keep the nasal tip
// and orbital rim more tightly attached than the mobile cheek pads.
static void column(Node *a,const FacialFrame *face,const Expression *e,
                   const Features *f,Vec q,Vec skin,Vec n,float eye){
    int side=q.x>0;
    const FaceSide *p=face->side+side;
    const CranialSide *b=face->bone.side+side;
    float x=magnitude(q.x),z=q.z,h=z-f->eyeZ;
    float lateral=ease((x-15)/36),mid=ease((x-4)/23);
    float jaw=ease((b->maxilla.z-z)/clamp(b->maxilla.z-b->body.z,22,80));
    jaw+=ease((33-x)/13)*(ease((f->lipZ+3-z)/7)-jaw);
    Vec moving=mixV(face->chin,mixV(b->body,p->angle,lateral),mid);
    Vec fixed=mixV(face->nasal,mixV(b->maxilla,p->malar,lateral),mid);
    Vec orbit=mixV(b->floor,b->roof,ease((h+9)/18));
    fixed=mixV(fixed,orbit,ease((h+29)/19)*ease((32-magnitude(x-eye))/17));
    Vec support=mixV(fixed,moving,jaw);
    float fat=fatDepth(p,q)+1.4f*ease(1-sq(x/22)-sq((z-face->chin.z)/16));
    float projection=clamp(dot(sub(q,support),n),0,22);
    float depth=clamp(4.5f+.76f*fat+.18f*projection,4,15);
    float forehead=ease((h-13)/25);
    depth+=(clamp(4.3f+.13f*face->bone.depth,3.5f,5.1f)-depth)*forehead;
    // Limit column convergence on the two steep walls of the nose.
    // Even opposing offsets stay within the six millimetre grid pitch.
    Vec inset=mul(n,depth);
    inset.x=clamp(inset.x,-2.4f,2.4f);
    inset.z=clamp(inset.z,-1.65f,1.65f);
    Vec base=sub(q,inset);
    Vec under=mixV(base,q,clamp(.37f+.024f*fat,.37f,.62f));
    Vec rotation=e->jaw>0?mul(sub(mul(jawPoint(e,mul(base,.001f)),1000),base),jaw):vec(0,0,0);
    Vec shear=sub(sub(skin,q),rotation);
    float slip=clamp(.64f-.026f*fat-.18f*forehead,.36f,.64f);
    Vec glide=add(rotation,mul(sub(shear,mul(n,dot(shear,n))),slip));
    glide=add(glide,mul(n,.49f*dot(shear,n)));
    Vec deep=add(base,rotation),fascia=add(under,glide);
    *a=(Node){base,deep,deep,0};
    a[PAD_N]=(Node){under,fascia,fascia,1};
    a[2*PAD_N]=(Node){q,skin,skin,.38f};
}
// Protect the actual seams, also between lattice points. The midline
// remains connected across the bridge, glabella, philtrum and chin.
float skinFreedom(const Features *f,float eye,float x,float z){
    x=magnitude(x);
    float lid=sq((x-eye)/17)+sq((z-f->eyeZ)/9);
    float mouth=sq(x/(f->mouth+3.f))+sq((z-f->lipZ)/8);
    float nose=ease(1-sq(x/13)-sq((z-f->noseZ)/23));
    return ease((lid-1)*.95f)*ease((mouth-1)*1.1f)*(1-.97f*nose);
}
void solvePad(CheekField *out,const FacialFrame *face,const Expression *e,
              const Features *f,const Vec *rest,const Vec *posed,float eye){
    U8 valid[PAD_N];
    Node *nodes=work.n;
    for(int z=0;z<PAD_V;z++)for(int x=0;x<PAD_U;x++){
        int i=indexAt(x,z);
        Vec q=rest[i],u=tangent(rest,x,z,0),v=tangent(rest,x,z,1);
        // A bounded slope keeps neighbouring deep samples in order,
        // particularly at the alar notch and above the eyebrow.
        Vec n=unit(vec(clamp(-u.y/12,-.48f,.48f),1,clamp(-v.y/12,-.26f,.26f)));
        column(nodes+i,face,e,f,q,posed[i],n,eye);
        float dx=magnitude(q.x);
        float lid=sq((dx-eye)/14.8f)+sq((q.z-f->eyeZ)/7.5f);
        float lip=sq(dx/(f->mouth+2.f))+sq((q.z-f->lipZ)/5.5f);
        BOOL seam=dx<f->mouth+2&&magnitude(q.z-f->lipZ)<4;
        BOOL eyeGap=magnitude(dx-eye)<15&&magnitude(q.z-f->eyeZ)<4;
        valid[i]=q.y>17&&magnitude(q.x-(x-PAD_U/2)*PAD_STEP)<1&&
            lid>1&&lip>1&&!seam&&!eyeGap;
    }
    topology(&work,valid);
    out->elements=work.count;
    relax(&work);
    for(int z=0;z<PAD_V;z++)for(int x=0;x<PAD_U;x++){
        int i=indexAt(x,z);
        Vec q=rest[i],d=sub(nodes[2*PAD_N+i].p,posed[i]);
        float rim=ease(x*.6f)*ease((PAD_U-1-x)*.6f)*ease(z*.7f)*ease((PAD_V-1-z)*.7f);
        float free=valid[i]?rim*ease((q.y-19)/22)*skinFreedom(f,eye,q.x,q.z):0;
        float weight=free*face->bone.confidence;
        float gain=1-.49f*ease((q.z-f->eyeZ+10)/28);
        out->sample[i].offset=mul(d,.85f*weight*gain/root(1+dot(d,d)*.60f));
        float before=area(rest,x,z),after=area(posed,x,z);
        out->sample[i].compression=before>5?weight*clamp(1-after/before,-.22f,.22f):0;
    }
}
// Smooth cubic transfer avoids facet-sized changes of normal as the
// skin travels across a chart boundary. Outside samples have zero weight.
static void basis(float t,float *b){
    float v=1-t;
    b[0]=v*v*v/6;b[1]=(4-6*t*t+3*t*t*t)/6;
    b[2]=(4-6*v*v+3*v*v*v)/6;b[3]=t*t*t/6;
}
PadResponse samplePad(const CheekField *field,float x,float z){
    float u=x/PAD_STEP+PAD_U/2,v=(z-PAD_BASE)*field->rowsPerMM;
    PadResponse r={0};
    if(u<=0||u>=PAD_U-1||v<=0||v>=PAD_V-1)return r;
    float a[4],b[4];
    basis(u-(int)u,a);basis(v-(int)v,b);
    for(int j=0;j<4;j++)for(int i=0;i<4;i++){
        int col=(int)u+i-1,row=(int)v+j-1;
        if((U32)col>=PAD_U||(U32)row>=PAD_V)continue;
        const PadResponse *p=field->sample+indexAt(col,row);
        float w=a[i]*b[j];
        r.offset=add(r.offset,mul(p->offset,w));
        r.compression+=p->compression*w;
    }
    // The spline's first interior coefficient still contributes right
    // at the boundary, so bring it to rest before leaving the chart.
    float border=ease(u)*ease(PAD_U-1-u)*ease(v)*ease(PAD_V-1-v);
    r.offset=mul(r.offset,border);r.compression*=border;
    return r;
}
// Sample only in tests immediately after the synchronous render. There
// is no second volume pass or persistent history on the film path.
float lastFaceVolumeError(int *count,int *inverted){
    const Lattice *l=&work;
    float sum=0;
    *count=l->count;*inverted=0;
    for(int i=0;i<l->count;i++){
        const Element *c=l->cells+i;
        const Node *n=l->n;
        float v=volume6(n[c->a].p,n[c->b].p,n[c->c].p,n[c->d].p);
        if(!(v*c->rest>0))(*inverted)++;
        sum+=magnitude(v/c->rest-1);
    }
    return l->count?sum/l->count:1;
}
static float errorOf(void){
    int count,inverted;
    float error=lastFaceVolumeError(&count,&inverted);
    return inverted||count!=MAX_CELLS?1:error;
}
// A fixed bone sheet, 15% normal compression and simultaneous shear.
// Exercise both windings and verify translation, apertures and midline.
BOOL cheekVolumeTest(void){
    Node *n=work.n;
    float initial=0,last=0;
    for(int sign=-1;sign<=1;sign+=2){
        for(int k=0;k<SHEETS;k++)for(int j=0;j<PAD_V;j++)for(int i=0;i<PAD_U;i++){
            Vec q=vec(sign*6.f*i,4.f*k,7.f*j);
            Vec p=vec(q.x+1.4f*k,.85f*q.y,q.z);
            n[k*PAD_N+indexAt(i,j)]=(Node){q,p,p,k==0?0:k==1?1:.38f};
        }
        topology(&work,NULL);
        if(work.count!=MAX_CELLS)return FALSE;
        initial=errorOf();
        relax(&work);
        last=errorOf();
        if(magnitude(initial-.15f)>.0001f||last>=.02f)return FALSE;
        for(int i=0;i<PAD_N;i++)if(dot(sub(n[i].p,n[i].rest),sub(n[i].p,n[i].rest)))return FALSE;
        for(int i=0;i<NODES;i++)n[i].p=n[i].goal=add(n[i].rest,vec(3,-4,7));
        relax(&work);
        if(errorOf()>.00001f)return FALSE;
    }
    U8 valid[PAD_N];memset(valid,1,sizeof valid);
    valid[PAD_N/2]=0;
    topology(&work,valid);
    if(work.count!=MAX_CELLS-48)return FALSE;
    for(int i=0;i<work.count;i++){
        Element c=work.cells[i];
        if(c.a%PAD_N==PAD_N/2||c.b%PAD_N==PAD_N/2||
           c.c%PAD_N==PAD_N/2||c.d%PAD_N==PAD_N/2)return FALSE;
    }
    static CheekField field;
    field.rowsPerMM=1.f/6;
    field.sample[PAD_N/2]=(PadResponse){{1,0,0},.16f};
    float h=PAD_BASE+6*(PAD_V/2);
    PadResponse left=samplePad(&field,-.01f,h),right=samplePad(&field,.01f,h);
    if(left.offset.x<.44f||magnitude(left.offset.x-right.offset.x)>.0001f||
       magnitude(left.compression-.16f*4/9)>.0001f||samplePad(&field,60,h).offset.x)return FALSE;
    Features f={111,10,15,70,14,36,23,12,0,0};
    if(skinFreedom(&f,31,0,36)||skinFreedom(&f,31,23,36)||
       skinFreedom(&f,31,-31,111)||skinFreedom(&f,31,31,111)||
       skinFreedom(&f,31,0,18)<.9f||skinFreedom(&f,31,0,138)<.9f)return FALSE;
    WCHAR msg[120];
    wsprintfW(msg,L"Cheek: full grid %d tetrahedra, volume error %d to %d ppm, locked base PASS\r\n",
        MAX_CELLS,(int)(initial*1000000+.5f),(int)(last*1000000+.5f));
    logLine(msg);return TRUE;
}
