#include "mesh.h"

// Body coordinates are sampled after collision and pressure. The upper
// boundary is the very first row of the articulated portrait. Rasterization
// consumes one actor completely before the next actor reuses this scratch.
enum { BASE=64, JAW=160, STEPS=10 };
typedef struct Cervical {
    Vertex base[BASE],row[2][JAW+1];
    Vec position[STEPS+1][JAW];
    float phase[JAW+1];
    U32 tone[JAW+1];
    float shelter[STEPS+1][JAW+1];
    int count,sides,steps,written;
    const Mesh *mesh;
    int first;
} Cervical;
static Cervical scratch;

Vertex *beginCervical(Makeup *m,int count){
    if(count<3||count>BASE)ExitProcess(ERROR_INVALID_DATA);
    m->neck=&scratch;
    scratch.count=count;scratch.written=0;
    return scratch.base;
}
static float smooth(float x){x=clamp(x,0,1);return x*x*(3-2*x);}
static float sq(float x){return x*x;}
static float band(float x){return 1/sq(1+x*x);}
static const Vertex *foot(const Cervical *c,int j){
    // The head runs clockwise from the nape. Body rings start at +X.
    int n=c->count;
    return c->base+((3*n+2)/4+n-j)%n;
}
static Vec footPoint(const Cervical *c,float u){
    int j=(int)u;
    return mixV(foot(c,j)->p,foot(c,j+1)->p,u-j);
}
static void curve(Cervical *c,Rig *r,const Vertex *edge,int i,Vec up,Vec right,Vec front){
    const Expression *e=&r->expression;
    float a=(2.f*i/c->sides-1)*PI;
    a-=.5f*sine(a);
    float x=sine(a),y=cosine(a),ax=x<0?-x:x;
    float u=clamp((a/(2*PI)+.5f)*c->count,0,(float)c->count);
    if(!i)u=0;
    c->phase[i]=u;
    Vec base=footPoint(c,u),top=edge->p;
    Vec radius=unit(add(mul(right,x),mul(front,y)));
    // Under the mandible the skin first follows the hyoid before
    // wrapping forward over the moving chin. Preserve the actor's scale.
    Vec neck=world(r,vec(x*.045f,y*.048f-.012f,0));
    Vec shift=sub(neck,top);
    shift=sub(shift,mul(up,dot(shift,up)));
    Vec delta=sub(top,base);
    float length=root(dot(delta,delta));
    float tension=clamp((length-.035f)*18,-.45f,.85f);
    float anterior=smooth((y+.17f)*1.32f);
    float hyoid=band(x/.47f)*anterior;
    float swallow=clamp(e->swallow,0,1);
    float work=clamp(e->startle+.4f*e->exertion+.26f*e->press,0,1);
    c->position[0][i]=base;c->position[c->steps][i]=top;
    for(int j=1;j<c->steps;j++){
        float t=(float)j/c->steps;
        float window=4*t*(1-t);
        float lift=band((t-.35f-.19f*swallow)/.23f);
        float tendon=band((ax-.37f-.54f*t)/.19f)*anterior;
        float pad=hyoid*band((t-.69f)/.23f);
        float muscle=tendon*(.0017f+.0016f*tension+.0011f*work);
        float relief=muscle+hyoid*lift*(.0025f+.0017f*swallow+.0009f*e->inhalation)
            +pad*(.0018f*e->jaw-.0012f*tension);
        // Endpoints remain exact even with large pitch or a compressed
        // throat. Side tension and swallowing move only interior rows.
        float width=clamp(length/.04f,0,1);
        Vec p=mixV(base,top,t);
        float follow=window*(.16f+.61f*t)*(.84f+.40f*anterior);
        p=add(p,mul(shift,follow*width));
        p=add(p,mul(radius,window*width*relief));
        p=add(p,mul(up,.0032f*window*width*hyoid*lift*swallow));
        if(r->drop&&p.z<0)p.z=0;
        c->position[j][i]=p;
    }
}
// A zipper consumes every edge exactly once, regardless of the two LODs.
// Do not resample the boundary itself: an interpolated point on a curved
// coarse edge would leave a T junction during camera motion.
static void attachBase(Rig *r,Cervical *c,Vertex *row){
    int i=0,j=0;
    Vertex a=*foot(c,0);
    a.u=a.v=a.bounce=a.sheen=0;
    while(i<c->count||j<c->sides){
        if(j==c->sides||(i<c->count&&i+1<c->phase[j+1])){
            Vertex b=*foot(c,++i);
            b.u=(float)i;b.v=b.bounce=b.sheen=0;
            emit(r,a,row[j],b,0,JUNCTION_MAP);
            a=b;
        }else{
            emit(r,a,row[j],row[j+1],0,JUNCTION_MAP);
            j++;
        }
    }
}
void joinCervical(Rig *r,const Vertex *chin,int sides){
    Makeup *m=r->makeup;
    Cervical *c=m->neck;
    if(sides<3||sides>JAW)ExitProcess(ERROR_INVALID_DATA);
    c->sides=sides;c->steps=r->detail==2?STEPS:r->detail?6:4;
    c->mesh=r->mesh;c->first=r->mesh->count;
    Vec origin=world(r,vec(0,0,0));
    Vec right=unit(sub(world(r,vec(1,0,0)),origin));
    Vec front=unit(sub(world(r,vec(0,1,0)),origin));
    Vec up=unit(cross(right,front));
    for(int i=0;i<sides;i++){
        curve(c,r,chin+i,i,up,right,front);
        c->tone[i]=sampleMakeup(m,FACE_MAP,chin[i].u,chin[i].v,chin[i].bounce,NULL,NULL);
    }
    c->phase[sides]=(float)c->count;
    c->tone[sides]=c->tone[0];
    memset(c->shelter,0,sizeof c->shelter);
    for(int j=1;j<=c->steps;j++){
        Vertex *row=c->row[j&1],*low=c->row[1-(j&1)];
        float t=(float)j/c->steps;
        for(int i=0;i<sides;i++){
            Vertex v;
            if(j==c->steps)v=chin[i];
            else{
                Vec across=sub(c->position[j][i+1==sides?0:i+1],c->position[j][i?i-1:sides-1]);
                Vec along=sub(c->position[j+1][i],c->position[j-1][i]);
                Vec n=unit(cross(along,across));
                v=(Vertex){c->position[j][i],0,0,sunTerm(r,n)};
                // Aperture of the sky below the mobile mandible. Measure
                // the overhang rather than painting a fixed dark stripe.
                Vec toJaw=sub(chin[i].p,v.p);
                float h=dot(up,toJaw);
                float reach=dot(front,toJaw);
                float over=reach/root(dot(toJaw,toJaw)+.000025f);
                float block=smooth((over+.05f)*1.4f)*smooth((.031f-h)*39);
                c->shelter[j][i]=block*4*t*(1-t);
            }
            v.u=c->phase[i];v.v=(float)i;v.bounce=t;
            row[i]=v;
        }
        row[sides]=row[0];row[sides].u=(float)c->count;row[sides].v=(float)sides;
        c->shelter[j][sides]=c->shelter[j][0];
        if(j==1)attachBase(r,c,row);
        else for(int i=0;i<sides;i++){
            emit(r,low[i],row[i],row[i+1],0,JUNCTION_MAP);
            emit(r,low[i],row[i+1],low[i+1],0,JUNCTION_MAP);
        }
    }
    c->written=c->mesh->count-c->first;
}
U32 shadeCervical(const Makeup *m,float lower,float upper,float t,float *light){
    const Cervical *c=m->neck;
    lower=clamp(lower,0,(float)c->count);upper=clamp(upper,0,(float)c->sides);
    int i=minI((int)lower,c->count-1),k=minI((int)upper,c->sides-1);
    const Vertex *a=foot(c,i),*b=foot(c,i+1);
    float u=lower-i,x=a->u+(b->u-a->u)*u,y=a->v+(b->v-a->v)*u;
    float z=a->bounce+(b->bounce-a->bounce)*u+t*(30+15*(1-y));
    float w=smooth((t-.53f-.13f*y)/(.47f-.13f*y));
    float diffuse=0;
    U32 throat=sampleMakeup(m,NECK_MAP,x,y,z,light?&diffuse:NULL,NULL);
    if(light)*light+=diffuse*(1-w);
    U32 jaw=mixColor(c->tone[k],c->tone[k+1],(int)(256*(upper-k)));
    U32 skin=mixColor(throat,jaw,(int)(256*w));
    float step=t*c->steps;
    int j=minI((int)clamp(step,0,(float)c->steps),c->steps-1);
    const float *lo=c->shelter[j]+k,*hi=c->shelter[j+1]+k;
    float p=lo[0]+(upper-k)*(lo[1]-lo[0]),q=hi[0]+(upper-k)*(hi[1]-hi[0]);
    return mixColor(skin,0x311712,(int)(60*(p+(q-p)*(step-j))));
}
// Audit the actual emitted triangle edges, not just the point generators.
// Each boundary interval must occur once in the new strip and once in
// the adjacent skin. Exact positions expose even subpixel split edges.
static BOOL samePoint(Vec a,Vec b){
    return a.x==b.x&&a.y==b.y&&a.z==b.z;
}
static BOOL paired(const Cervical *c,BOOL jaw){
    const int n=jaw?c->sides:c->count;
    int before[JAW]={0},after[JAW]={0};
    int last=c->first+c->written+(jaw?2*n:0);
    if(last>c->mesh->count)return FALSE;
    for(int j=jaw?c->first:0;j<last;j++){
        const Facet *f=c->mesh->faces+j;
        BOOL strip=f->material==JUNCTION_MAP;
        if(!strip&&f->material!=(jaw?FACE_MAP:NECK_MAP))continue;
        const Vertex *v[]={&f->a,&f->b,&f->c};
        for(int k=0;k<3;k++){
            const Vertex *a=v[k],*b=v[(k+1)%3];
            if(strip&&(a->bounce!=(float)jaw||b->bounce!=(float)jaw))continue;
            for(int i=0;i<n;i++){
                int next=(i+1)%n;
                Vec p=jaw?c->position[c->steps][i]:c->base[i].p;
                if(!samePoint(a->p,p)&&!samePoint(b->p,p))continue;
                Vec q=jaw?c->position[c->steps][next]:c->base[next].p;
                if((samePoint(a->p,p)&&samePoint(b->p,q))||(samePoint(b->p,p)&&samePoint(a->p,q))){
                    if(strip)after[i]++;else before[i]++;
                    break;
                }
            }
        }
    }
    for(int j=0;j<n;j++)if(after[j]!=1||before[j]!=1)return FALSE;
    return TRUE;
}
BOOL checkCervical(int frame,BOOL fitted){
    Cervical *c=&scratch;
    if(!fitted)return !c->written;
    int count=c->written;
    BOOL connected=count&&paired(c,FALSE)&&paired(c,TRUE);
    c->written=0;
    if(count!=c->count+(2*c->steps-1)*c->sides||!connected)return FALSE;
    for(int j=0;j<count;j++){
        const Facet *f=&c->mesh->faces[c->first+j];
        Vec a=sub(f->a.p,f->b.p),b=sub(f->a.p,f->c.p);
        if(f->material!=JUNCTION_MAP||!(dot(a,a)<.04f&&dot(b,b)<.04f))return FALSE;
    }
    if(frame==0){
        WCHAR line[112];
        wsprintfW(line,L"Cervical skin: %d to %d vertices, %d strips, %d triangles, mesh %d/%d\r\n",
            c->count,c->sides,c->steps,count,c->mesh->count,c->mesh->capacity);
        logLine(line);
    }
    return TRUE;
}
