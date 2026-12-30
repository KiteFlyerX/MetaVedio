#include "mesh.h"

// Body coordinates are sampled after collision and pressure. The upper
// boundary is the very first row of the articulated portrait. Rasterization
// consumes one actor completely before the next actor reuses this scratch.
enum { BASE=64, JAW=160, STEPS=10 };
typedef struct Cervical {
    Vertex base[BASE],row[2][JAW+1];
    Vec collarNormal[BASE],jawNormal[JAW];
    Vec position[STEPS+1][JAW];
    Vec medial[2][STEPS],lateral[2][STEPS],rear[2][STEPS];
    float flex[2],traps[2];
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
    memset(scratch.collarNormal,0,count*sizeof(Vec));
    memset(scratch.jawNormal,0,sizeof scratch.jawNormal);
    return scratch.base;
}
void cervicalNormal(Makeup *m,int index,Vec normal,BOOL jaw){
    if((U32)index>=(U32)(jaw?JAW:BASE))ExitProcess(ERROR_INVALID_DATA);
    (jaw?m->neck->jawNormal:m->neck->collarNormal)[index]=normal;
}
static float smooth(float x){x=clamp(x,0,1);return x*x*(3-2*x);}
// The neck is shared by the fitted shirt and the collision shell. Its
// transverse dimension follows the measured jaw as well as body build.
// Return a correction in the unscaled torso frame for both cut patterns.
float cervicalSpread(const Shape *shape,float width,float height){
    if(!shape||height<=1.46f||height>=1.62f)return 0;
    float face=shape->face?.01f*shape->face:1,jaw=shape->jaw?.01f*shape->jaw:1;
    float target=.054f+.026f*(face-1)+.014f*(jaw-1)+.024f*(width-1);
    float gain=clamp(target/clamp(width,.7f,1.3f)-.044f,.003f,.014f);
    return gain*smooth((height-1.46f)/.078f)*smooth((1.62f-height)/.070f);
}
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
// Remove only the component that would cross the neighbouring skin.
// Projecting the chord keeps tangential slip during large head turns.
// Both derivatives shrink with the local gap on the compressed side.
static Vec rimTangent(Vec chord,Vec normal){
    float n=dot(normal,normal);
    if(n<1.e-6f)return chord;
    return sub(chord,mul(normal,dot(chord,normal)/n));
}
// Sample attachments in the torso frame before switching the rig to the
// head. The inner clavicle follows only part of the socket excursion.
void cervicalLoad(Rig *r,float width,int side,Vec socket,float activation,float compression){
    Makeup *m=r->makeup;
    float sign=side?1.f:-1.f;
    m->sternum=world(r,vec(0,.060f*width,1.459f));
    Vec bone=vec(sign*.055f*width,.039f*width,1.462f);
    float scale=.32f/root(1+dot(socket,socket)*230);
    m->clavicle[side]=world(r,add(bone,mul(socket,scale)));
    m->shoulderWork[side]=clamp(.57f*activation+.48f*compression+socket.z*6,0,1);
}
// Intersect the sternal and clavicular paths with local neck sections.
// Their bearings, including the rotation of the head relative to the
// collar, are shared by the entire ring. No history or camera input.
static Vec bearing(Vec q,Vec axis){
    return unit(sub(q,mul(axis,dot(q,axis))));
}
static void recruit(Cervical *c,const Makeup *m,Rig *r,Vec up,Vec headFront){
    Vec back=footPoint(c,0),fore=footPoint(c,.5f*c->count);
    Vec right=unit(sub(footPoint(c,.75f*c->count),footPoint(c,.25f*c->count)));
    Vec axis=unit(cross(right,sub(fore,back)));
    Vec centre=mixV(fore,back,.5f);
    Vec atlas=world(r,vec(0,-.028f,.055f));
    const Expression *e=&r->expression;
    float turn=-dot(headFront,right),tilt=dot(up,right),nod=-dot(headFront,axis);
    float brace=clamp(e->startle+.4f*e->exertion+.26f*e->press,0,1);
    for(int k=0;k<2;k++){
        float sign=k?1.f:-1.f;
        Vec mastoid=world(r,vec(.052f*sign,-.036f,.059f));
        Vec origin=mixV(m->sternum,m->clavicle[k],.17f);
        Vec delta=sub(mastoid,origin);
        float rest=.156f*clamp(r->scale.z,.8f,1.2f);
        float shortening=clamp(1-root(dot(delta,delta))/rest,-.32f,.32f);
        float load=m->shoulderWork[k];
        float drive=clamp(.19f+sign*(.82f*turn+.74f*tilt)+.76f*shortening+
            .36f*nod+.50f*brace+.23f*load,0,1);
        c->flex[k]=drive;
        c->traps[k]=clamp(.12f+.71f*load+.32f*brace-.55f*nod+sign*.53f*tilt,0,1);
        float start=clamp(dot(sub(centre,origin),axis)/clamp(dot(delta,axis),.04f,.24f),.21f,.88f);
        for(int j=1;j<c->steps;j++){
            float t=(float)j/c->steps;
            float h=start+(.95f-start)*t;
            Vec z=unit(mixV(axis,up,t)),o=mixV(centre,atlas,t);
            c->medial[k][j]=bearing(sub(mixV(origin,mastoid,h),o),z);
            c->lateral[k][j]=bearing(sub(mixV(m->clavicle[k],mastoid,h),o),z);
            c->rear[k][j]=bearing(sub(mixV(m->clavicle[k],atlas,.60f*t),o),z);
            c->rear[k][j]=unit(sub(c->rear[k][j],mul(headFront,1.45f)));
        }
    }
}
static float bulge(float x){
    // Surround each belly with a broad, shallow relief zone.
    return 1.33f/sq(1+x)-.33f/sq(1+.26f*x);
}
static float contract(const Cervical *c,int j,Vec radial){
    float t=(float)j/c->steps;
    float amount=0;
    for(int k=0;k<2;k++){
        float s=bulge((1-dot(radial,c->medial[k][j]))*23);
        float p=bulge((1-dot(radial,c->lateral[k][j]))*16);
        float rear=bulge((1-dot(radial,c->rear[k][j]))*8);
        amount+=(.00085f+.00285f*c->flex[k])*(.59f*s+.55f*p)
            +(.00042f+.00235f*c->traps[k])*rear*(1-.59f*t);
    }
    return clamp(amount,-.00095f,.0045f);
}
// Between the mandibular body and the neck, the floor of the mouth
// turns inward behind the bony rim. Fat over the angle fills some of
// this recess. Keep the midline hyoid and posterior neck independent.
static float jawRecess(const FacialFrame *face,float x,float y,float opening){
    if(!face||y<=-.2f)return 0;
    const FaceSide *s=face->side+(x>0);
    float span=(x<0?-s->angle.x:s->angle.x);
    float depth=clamp(.19f*span-.72f*s->lowDepth,2,9);
    float side=smooth((x*x-.06f)*2.6f)*smooth((y+.2f)*2.2f);
    return .001f*depth*side*face->bone.confidence*(1-.36f*opening);
}
static void curve(Cervical *c,Rig *r,const Vertex *edge,int i,Vec up,Vec right,Vec front){
    const Expression *e=&r->expression;
    float a=(2.f*i/c->sides-1)*PI;
    a-=.5f*sine(a);
    float x=sine(a),y=cosine(a);
    float u=clamp((a/(2*PI)+.5f)*c->count,0,(float)c->count);
    if(!i)u=0;
    c->phase[i]=u;
    Vec base=footPoint(c,u),top=edge->p;
    Vec high=unit(add(mul(right,x),mul(front,y)));
    Vec low=unit(sub(base,mixV(footPoint(c,0),footPoint(c,.5f*c->count),.5f)));
    Vec delta=sub(top,base);
    int column=(int)u;
    const Vec *normals=c->collarNormal;
    Vec bottom=mixV(normals[foot(c,column)-c->base],normals[foot(c,column+1)-c->base],u-column);
    Vec start=rimTangent(delta,bottom),end=rimTangent(delta,c->jawNormal[i]);
    float length=root(dot(delta,delta));
    float tension=clamp((length-.035f)*18,-.45f,.85f);
    float anterior=smooth((y+.17f)*1.32f);
    float hyoid=band(x/.47f)*anterior;
    float swallow=clamp(e->swallow,0,1);
    float jaw=clamp(e->jaw,0,1);
    float recess=jawRecess(r->face,x,y,jaw);
    // Raise the mouth floor behind the mental point, then turn it down
    // towards the larynx. A lowered jaw flattens the arch. Measure the
    // available span after head rotation so short spans cannot buckle.
    float arch=0;
    if(r->face){
        float room=clamp(dot(delta,front)-.012f,0,.045f);
        float thin=clamp(1.2f-.07f*r->face->side[x>0].lowDepth,.56f,1);
        arch=.125f*room*thin*smooth((y-.23f)*1.55f)*r->face->bone.confidence;
        arch*=1-.76f*jaw;
    }
    // At large openings the tip of the jaw can descend below the
    // anterior neck rim. Let the compressed floor of the mouth round
    // underneath it instead of stretching a flat shelf to the chin.
    // The paired digastric bellies span more of the jaw than the hyoid.
    float crowd=smooth((.018f-dot(delta,up))/.021f);
    float sling=anterior*band(x/.54f)*smooth(length/.006f)*
        (.00045f+crowd*(.00025f+.0024f*jaw))*(1-.58f*swallow);
    c->position[0][i]=base;c->position[c->steps][i]=top;
    for(int j=1;j<c->steps;j++){
        float t=(float)j/c->steps;
        float window=sq(4*t*(1-t));
        Vec radius=unit(mixV(low,high,smooth(t)));
        float lift=band((t-.35f-.19f*swallow+.08f*jaw)/.23f);
        float pad=hyoid*band((t-.69f+.12f*jaw)/.23f);
        float relief=contract(c,j,radius)+hyoid*lift*(.0025f+.0017f*swallow+.0009f*e->inhalation)
            +pad*(.0018f*jaw-.0012f*tension-.0009f*swallow);
        // Endpoints remain exact even with large pitch or a compressed
        // throat. Side tension and swallowing move only interior rows.
        float width=clamp(length/.04f,0,1);
        // Cubic Hermite interpolation shares both tangent planes. A
        // squared envelope keeps muscle displacement and its derivative
        // zero at both rims. Keep the submental hollow behind the chin.
        Vec p=add(mixV(base,top,smooth(t)),mul(sub(mul(start,1-t),mul(end,t)),t*(1-t)));
        float hollow=clamp(dot(front,delta)*.14f,0,.006f)*hyoid*(1-.43f*swallow);
        p=sub(p,mul(front,window*width*hollow));
        p=add(p,mul(radius,window*width*(relief-recess*smooth(1.66f*t))));
        float excursion=width*(.0032f*hyoid*lift*swallow-.0017f*pad*jaw);
        p=add(p,mul(up,window*(excursion-1.65f*t*sling+arch*(1.26f-.5f*t))));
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
    recruit(c,m,r,up,front);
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
                float a=2*PI*(c->phase[i]/c->count-.5f);
                float side=sine(a),face=cosine(a);
                float reach=dot(front,toJaw)*clamp(face,0,1)
                    +dot(right,toJaw)*side*smooth((face+.22f)*2);
                float over=reach/root(dot(toJaw,toJaw)+.000025f);
                float block=smooth((over+.05f)*1.4f)*smooth((.031f-h)*39);
                c->shelter[j][i]=block*6.75f*t*t*(1-t);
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
    float w=smooth((t-.28f-.08f*y)/(.72f-.08f*y));
    float diffuse=0;
    U32 throat=sampleMakeup(m,NECK_MAP,x,y,z,light?&diffuse:NULL,NULL);
    if(light)*light+=diffuse*(1-w);
    U32 jaw=mixColor(c->tone[k],c->tone[k+1],(int)(256*(upper-k)));
    U32 skin=mixColor(throat,jaw,(int)(256*w));
    float step=t*c->steps;
    int j=minI((int)clamp(step,0,(float)c->steps),c->steps-1);
    const float *lo=c->shelter[j]+k,*hi=c->shelter[j+1]+k;
    float p=lo[0]+(upper-k)*(lo[1]-lo[0]),q=hi[0]+(upper-k)*(hi[1]-hi[0]);
    return mixColor(skin,0x311712,(int)(62*(p+(q-p)*(step-j))));
}
// Audit the actual emitted triangle edges, not just the point generators.
// Each boundary interval must occur once in the new strip and once in
// the adjacent skin. Exact positions expose even subpixel split edges.
static BOOL samePoint(Vec a,Vec b){
    return a.x==b.x&&a.y==b.y&&a.z==b.z;
}
// Exercise the same attachment, recruitment and interior vertex paths as
// a fitted actor. Rotate the complete test frame to exclude world-axis cues.
static Vec probe(Cervical *c,Rig *r,float heading,float turn,float load,float swallow,float jaw){
    r->cs=cosine(heading);r->sn=sine(heading);r->origin=vec(.23f,-.12f,.4f);
    r->scale=vec(1,1,1);
    r->expression.swallow=swallow;r->expression.jaw=jaw;
    c->steps=10;c->count=40;c->sides=80;
    beginCervical(r->makeup,c->count);
    for(int k=0;k<2;k++)
        cervicalLoad(r,1,k,vec(0,0,k?.035f*load:0),k?load:0,0);
    for(int i=0;i<c->count;i++){
        float a=2*PI*i/c->count;
        c->base[i].p=world(r,vec(.044f*cosine(a),.004f+.050f*sine(a),1.543f));
        cervicalNormal(r->makeup,i,normalOf(r,vec(cosine(a),sine(a),0)),FALSE);
    }
    r->origin=world(r,vec(0,.032f,1.553f));
    r->cs=cosine(heading+turn);r->sn=sine(heading+turn);
    Vec right=vec(r->cs,r->sn,0),front=vec(-r->sn,r->cs,0),up=vec(0,0,1);
    recruit(c,r->makeup,r,up,front);
    Vertex chin={0};
    chin.p=world(r,vec(0,.076f,0));
    cervicalNormal(r->makeup,40,sub(mul(front,.6f),mul(up,.8f)),TRUE);
    curve(c,r,&chin,40,up,right,front);
    Vec q=sub(c->position[5][40],chin.p);
    return vec(dot(q,right),dot(q,front),q.z);
}
BOOL cervicalTest(void){
    Cervical *c=&scratch;
    Rig *r=allocate(sizeof *r);
    memset(r,0,sizeof *r);r->makeup=allocate(sizeof *r->makeup);
    Vec rest=probe(c,r,0,0,0,0,0);
    // Neither rim may acquire a normal velocity from the interpolation.
    // A collapsed edge must also yield a finite, stationary tangent.
    Vec chord=sub(c->position[10][40],c->position[0][40]);
    Vec lower=c->collarNormal[10],upper=c->jawNormal[40];
    Vec first=rimTangent(chord,lower),last=rimTangent(chord,upper);
    Shape shape={0};
    float average=cervicalSpread(&shape,1,1.543f);
    shape.jaw=115;
    BOOL smoothJoin=sq(dot(first,lower))+sq(dot(last,upper))<1.e-11f&&
        dot(first,chord)>0&&dot(last,chord)>0&&
        samePoint(rimTangent(vec(0,0,0),upper),vec(0,0,0))&&
        average>.009f&&average<.011f&&cervicalSpread(&shape,1,1.543f)>average+.001f&&
        !cervicalSpread(&shape,1,1.45f)&&!cervicalSpread(&shape,1,1.62f);
    float trap=contract(c,3,c->rear[1][3]);
    Vec lift=sub(probe(c,r,0,0,0,1,0),rest);
    Vec drop=sub(probe(c,r,0,0,0,0,1),rest);
    BOOL ok=smoothJoin&&lift.z>.001f&&drop.z<-.0005f;
    FacialFrame head={0};
    head.bone.confidence=1;
    head.side[0].angle.x=-48;head.side[1].angle.x=48;
    head.side[0].lowDepth=head.side[1].lowDepth=5;
    float recess=jawRecess(&head,.8f,.6f,0);
    ok=ok&&recess>.004f&&recess==jawRecess(&head,-.8f,.6f,0)
        &&!jawRecess(&head,0,1,0)&&!jawRecess(&head,.8f,-.6f,0)
        &&jawRecess(&head,.8f,.6f,1)<recess;
    head.side[0].lowDepth+=2;
    ok=ok&&jawRecess(&head,-.8f,.6f,0)<recess&&jawRecess(&head,.8f,.6f,0)==recess;
    r->face=&head;
    Vec arch=probe(c,r,0,0,0,0,0);
    Vec open=probe(c,r,0,0,0,0,1);
    ok=ok&&arch.z>rest.z+.002f&&open.z<arch.z-.002f;
    r->face=NULL;
    probe(c,r,0,0,1,0,0);
    float raise=contract(c,3,c->rear[1][3])-trap;
    ok=ok&&raise>.0004f&&c->traps[1]>c->traps[0]+.45f;
    Vec turned=probe(c,r,0,.48f,0,0,0);
    float delta=c->flex[1]-c->flex[0];
    float side=contract(c,5,c->medial[1][5]);
    Vec diff=sub(probe(c,r,1.2f,.48f,0,0,0),turned);
    ok=ok&&delta>.35f&&dot(diff,diff)<1.e-11f&&sq(side-contract(c,5,c->medial[1][5]))<1.e-11f;
    probe(c,r,0,-.48f,0,0,0);
    ok=ok&&sq(c->flex[0]-c->flex[1]-delta)<.00001f&&sq(side-contract(c,5,c->medial[0][5]))<1.e-11f;
    Vec replay=probe(c,r,0,0,0,0,0);
    ok=ok&&samePoint(rest,replay)&&samePoint(c->position[0][40],c->base[10].p)
        &&samePoint(c->position[10][40],world(r,vec(0,.076f,0)));
    Vertex lowJaw={0};
    lowJaw.p=world(r,vec(0,.049f,-.014f));
    r->expression.jaw=1;
    curve(c,r,&lowJaw,40,vec(0,0,1),vec(1,0,0),vec(0,1,0));
    float round=lowJaw.p.z-c->position[6][40].z;
    ok=ok&&round>.002f&&round<.010f&&samePoint(lowJaw.p,c->position[10][40]);
    WCHAR line[144];
    wsprintfW(line,L"Neck: swallow %d um, jaw %d um, shoulder %d um, turn drive difference %d permille\r\n",
        (int)(lift.z*1.e6f),(int)(drop.z*1.e6f),(int)(raise*1.e6f),(int)(delta*1000));
    logLine(line);
    release(r->makeup);release(r);
    return ok;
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
