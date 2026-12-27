#include "solid.h"

// The arms share the lateral faces of the thorax. The legs share
// separate patches of the pelvis, leaving the medial thighs independent.
// The same low-to-high diagonal is used on both sides of every cell face.
enum { NX=35, NY=5, NZ=36, PLANE=NX*NY, NODES=PLANE*NZ, CELLS=1200 };
typedef struct { int i[4]; } Tet;
typedef struct {int a,b;float target,gain;} Fascicle;
struct BodySolid {
    Tet tet[6*CELLS];
    Fascicle link[NODES];
    int links;
    int count,nodes,active[NODES];
    Vec rest[NODES],p[NODES],target[NODES];
    Vec transfer[NODES];
    float weight[NODES];
    float mobility[NODES],sixVolume;
};
static int indexOf(int x,int y,int z){return x+17+(y+2)*NX+z*PLANE;}
static int inside(int x,int y,int z){
    if(z<18)return (x>=1&&x<4)||(x>=-4&&x< -1);
    if(z>=29)return x>=-2&&x<2;
    if(x>=-4&&x<4)return 1;
    return z>=25&&y>=-1&&y<1;
}
static void connect(BodySolid *s){
    static const int axes[3]={1,NX,PLANE};
    for(int z=0;z<35;z++)for(int y=-2;y<2;y++)for(int x=-17;x<17;x++){
        if(!inside(x,y,z))continue;
        int a=indexOf(x,y,z),d=a+1+NX+PLANE;
        if(s->count+6>COUNT(s->tet))ExitProcess(ERROR_BUFFER_OVERFLOW);
        for(int k=0;k<3;k++){
            int b=a+axes[k],c=d-axes[(k+2)%3];
            s->tet[s->count++]=(Tet){{a,b,c,d}};
            s->tet[s->count++]=(Tet){{a,c,a+axes[(k+1)%3],d}};
        }
    }
    for(int j=0;j<s->count;j++)for(int k=0;k<4;k++){
        int i=s->tet[j].i[k];
        if(s->mobility[i])continue;
        s->active[s->nodes++]=i;
        s->mobility[i]=1;
    }
}

// A shorter fascicle draws both ends of the belly inward. Transverse
// expansion is solved by volume constraints, not by scaling its radius.
static float belly(const JointDrive *m,float t,float across,int arm){
    float u=4*t*(1-t),w=clamp(.5f+.5f*across,0,1);
    float a=m->shortening[0],b=m->shortening[1];
    float shorten=arm?w*a+(1-w)*b:w*b+(1-w)*a;
    return u*u*(.5f-t)*shorten;
}
// A material edge follows a local bundle of fibres. Shortening is solved
// with the same mobile nodes as external pressure and volume preservation.
// The pre-existing joint drive remains available to non-routed fall poses.
static float bundleProfile(float u,float centre,float radius){
    float d=(u-centre)/radius,w=clamp(1-d*d,0,1);
    return w*w;
}
static void attach(BodySolid *s,int a,int b,float length,float strength){
    if(strength<=0)return;
    if(s->links>=COUNT(s->link))ExitProcess(ERROR_BUFFER_OVERFLOW);
    float strain=clamp(strength,0,1);
    s->link[s->links++]=(Fascicle){a,b,length*(1-.165f*strain),.36f+.29f*strain};
}
static void fibreLinks(BodySolid *s,int i,int x,int y,int z,float dx,float dz,const FibreField *field){
    int k=x>0,ax=k?x:-x;
    const TensilePath *p=field->bank[k].path;
    const FibreBand *band=field->side[k];
    if(ax>4){
        float u=(ax-4.5f)/7.f,front=.5f+.5f*y;
        float strength;
        if(ax<=11){
            float elbow=p[BRACHIALIS].belly*bundleProfile(u,.73f,.31f);
            float flex=p[LONG_BICEPS].belly*bundleProfile(u,.49f,.49f);
            float extend=p[LONG_TRICEPS].belly*bundleProfile(u,.41f,.52f);
            strength=front*(.89f*flex+.48f*elbow)+(1-front)*extend;
            strength+=.31f*bundleProfile(u,.14f,.24f)*clamp(band[SOFT_TRAP].muscle.pull.z/.014f,0,1);
        }else{
            u=(ax-11.5f)/6.f;
            strength=bundleProfile(u,.36f,.46f)*clamp(band[SOFT_FOREARM].muscle.pull.z/.017f,0,1);
        }
        attach(s,i,i+(k?-1:1),dx,strength);
    }else if(z<18){
        float front=.5f+.25f*y,outer=(ax-2.5f)/1.5f;
        float strength;
        if(z>=9){
            float u=(17.5f-z)/9.f;
            float quad=.62f*p[VASTI].belly*bundleProfile(u,.62f-.12f*outer,.47f)
                      +.53f*p[RECTUS_FEMORIS].belly*bundleProfile(u,.46f,.44f);
            float ham=p[HAMSTRINGS].belly*bundleProfile(u,.47f,.48f);
            strength=front*quad+(1-front)*ham;
        }else{
            float u=(8.5f-z)/9.f;
            float calf=.83f*p[GASTROCNEMIUS].belly*bundleProfile(u,.32f-.055f*outer,.34f)
                      +.55f*p[SOLEUS].belly*bundleProfile(u,.53f,.4f);
            strength=(1-front)*calf+front*p[TIBIALIS].belly*bundleProfile(u,.4f,.41f);
        }
        attach(s,i,i+PLANE,dz,strength);
    }else if(z<29){
        float t=(z-17.5f)/11.f;
        float hip=p[GLUTEUS].belly*clamp(-.55f*y,0,1)*bundleProfile(t,.1f,.23f);
        float chest=band[SOFT_COAT].muscle.pull.z*bundleProfile(t,.51f,.52f);
        float shoulder=band[SOFT_TRAP].muscle.pull.z*bundleProfile(t,.87f,.2f);
        attach(s,i,i+PLANE,dz,.8f*hip+28*chest+32*shoulder);
    }
}
static void shorten(BodySolid *s,const Fascicle *f){
    int a=f->a,b=f->b;
    Vec d=sub(s->p[b],s->p[a]);
    float length=root(dot(d,d));
    if(length<=f->target)return;
    float wa=s->mobility[a],wb=s->mobility[b];
    Vec correction=mul(d,f->gain*(length-f->target)/(length*(wa+wb)));
    s->p[a]=add(s->p[a],mul(correction,wa));
    s->p[b]=sub(s->p[b],mul(correction,wb));
}
BodySolid *beginSolid(const DropMap *map){
    static BodySolid s;
    if(!s.count)connect(&s);
    s.links=0;
    float dx=.046f*map->scene.width,dy=.047f*map->scene.width,dz=.05f*map->scene.height;
    s.sixVolume=dx*dy*dz;
    const DropSample *f=map->sample;
    BOOL routed[2]={FALSE,FALSE};
    for(int k=0;k<2;k++)for(int path=0;path<PATH_COUNT;path++)
        if(f->field.bank[k].path[path].length>0)routed[k]=TRUE;
    for(int j=0;j<s.nodes;j++){
        int i=s.active[j],x=i%NX-17,y=i/NX%NY-2,z=i/PLANE;
        int side=x>0,ax=side?x:-x;
        Vec p=vec(x*dx,y*dy,z*dz),d={0};
        float mobility=1;
        if(ax>4){
            float t=(ax-4)/7.f;
            const JointDrive *m=&f->joint[1][side];
            float u=t>1?(ax-11)/6.f:t;
            d.x=(side?dx:-dx)*(t>1?2.7f:7.f)*belly(m,u,(float)y,1);
            if(!y&&z==27)mobility=.13f;
        }else if(z<18){
            float t=(18-z)/9.f;
            const JointDrive *m=&f->joint[0][side];
            d.z=-dz*(t>1?3.8f:9.f)*belly(m,t>1?t-1:t,.5f*y,0);
            if(!y&&(ax==2||ax==3))mobility=.22f;
        }else{
            float t=clamp((z-18)/11.f,0,1);
            const FibreBand *band=&f->field.side[side][SOFT_COAT];
            float w=4*t*(1-t);
            d=mul(band->muscle.pull,.37f*w*w);
            d.z*=1-2*t;
            if(!y&&ax<2)mobility=.16f;
        }
        if(routed[side]){
            // Avoid duplicating envelope shortening on routed limbs.
            if(ax>4||z<18)d=vec(0,0,0);
            fibreLinks(&s,i,x,y,z,dx,dz,&f->field);
        }
        s.mobility[i]=mobility;
        s.transfer[i]=vec(0,0,0);s.weight[i]=0;
        s.rest[i]=p;
        s.target[i]=s.p[i]=add(p,mul(d,mobility));
    }
    return &s;
}

Binding bindSolid(Vec material,Axes axes){
    // Restrict the last sample to the final cell, including the tips.
    Vec u=add(material,vec(17,2,0));
    int x=limit((int)u.x,0,NX-2),y=limit((int)u.y,0,NY-2),z=limit((int)u.z,0,NZ-2);
    float v[]={u.x-x,u.y-y,u.z-z};
    int order[]={1,NX,PLANE};
    for(int j=0;j<2;j++)for(int k=j+1;k<3;k++)if(v[j]<v[k]){
        float a=v[j];v[j]=v[k];v[k]=a;
        int b=order[j];order[j]=order[k];order[k]=b;
    }
    int i=x+y*NX+z*PLANE;
    return (Binding){{i,i+order[0],i+order[0]+order[1],i+1+NX+PLANE},
        {1-v[0],v[0]-v[1],v[1]-v[2],v[2]},axes};
}
Vec readSolid(const BodySolid *s,const Binding *b){
    Vec d={0};
    for(int j=0;j<4;j++){
        int i=b->node[j];
        d=add(d,mul(sub(s->p[i],s->rest[i]),b->weight[j]));
    }
    return rotateAxes(&b->frame,d);
}
// Transpose of the interpolation stencil. A pressure or a tangential
// traction at one surface sample also reaches its neighbours in depth.
void pressSolid(BodySolid *s,const Binding *b,Vec shift){
    Vec d=projectAxes(&b->frame,shift);
    for(int j=0;j<4;j++){
        int i=b->node[j];
        s->p[i]=add(s->p[i],mul(d,b->weight[j]*s->mobility[i]));
    }
}
// Average the pressure over each material site's footprint. Refining
// the surface must not multiply the force by its tessellation density.
void transmitSolid(BodySolid *s,const Binding *b,Vec traction){
    Vec local=projectAxes(&b->frame,traction);
    for(int j=0;j<4;j++){
        int i=b->node[j];
        float w=b->weight[j];
        s->weight[i]+=w;
        s->transfer[i]=add(s->transfer[i],mul(local,w));
    }
}
void commitTraction(BodySolid *s){
    for(int j=0;j<s->nodes;j++){
        int i=s->active[j];
        if(s->weight[i]<=0)continue;
        Vec d=mul(s->transfer[i],s->mobility[i]/clamp(s->weight[i],1,10000));
        s->p[i]=add(s->p[i],d);
        s->transfer[i]=vec(0,0,0);s->weight[i]=0;
    }
}
static float signedSix(const BodySolid *s,const int *id){
    Vec a=s->p[id[0]];
    return dot(sub(s->p[id[1]],a),cross(sub(s->p[id[2]],a),sub(s->p[id[3]],a)));
}
static void restore(BodySolid *s,const int *id){
    Vec a=s->p[id[0]],b=sub(s->p[id[1]],a),c=sub(s->p[id[2]],a),d=sub(s->p[id[3]],a);
    Vec g[4];
    g[1]=cross(c,d);g[2]=cross(d,b);g[3]=cross(b,c);
    g[0]=mul(add(g[1],add(g[2],g[3])),-1);
    float den=0;
    for(int j=0;j<4;j++)den+=s->mobility[id[j]]*dot(g[j],g[j]);
    float lambda=.86f*(s->sixVolume-dot(b,g[1]))/(den+1.e-16f);
    for(int j=0;j<4;j++){
        int i=id[j];
        s->p[i]=add(s->p[i],mul(g[j],s->mobility[i]*lambda));
    }
}
void relaxSolid(BodySolid *s,int passes){
    for(int k=0;k<passes;k++){
        // A material tether supplies shear stiffness in the rotating
        // bone frame. Alternate directions to avoid a preferred side.
        for(int j=0;j<s->nodes;j++){
            int i=s->active[j];
            s->p[i]=mixV(s->p[i],s->target[i],.061f);
        }
        for(int j=0;j<s->links;j++)shorten(s,s->link+(k&1?s->links-1-j:j));
        for(int j=0;j<s->count;j++)restore(s,s->tet[k&1?s->count-1-j:j].i);
    }
}
SolidStats measureSolid(const BodySolid *s){
    SolidStats r={.nodes=s->nodes,.tets=s->count,.minJ=2};
    double sum=0;
    for(int j=0;j<s->count;j++){
        float v=signedSix(s,s->tet[j].i)/s->sixVolume;
        sum+=v;
        if(v<r.minJ)r.minJ=v;
        if(v>r.maxJ)r.maxJ=v;
    }
    r.volumeError=(float)(sum/s->count-1);
    if(r.volumeError<0)r.volumeError=-r.volumeError;
    for(int j=0;j<s->nodes;j++){
        int i=s->active[j];
        Vec d=sub(s->p[i],s->rest[i]);
        if(dot(d,d)>r.excursion*r.excursion)r.excursion=root(dot(d,d));
    }
    return r;
}

static BOOL bundleTests(DropMap *map){
    // Isolate one posterior calf. Read across the axis of shortening,
    // not at an endpoint of an actuated edge.
    map->snapshot=(DropSample){0};
    TensilePath *p=map->snapshot.field.bank[1].path;
    p[GASTROCNEMIUS]=(TensilePath){.41f,780,.94f};
    p[SOLEUS]=(TensilePath){.35f,670,.79f};
    BodySolid *s=beginSolid(map);
    if(!s->links)return FALSE;
    relaxSolid(s,7);
    int calf=indexOf(3,-2,6),opposite=indexOf(-3,-2,6),thigh=indexOf(3,-2,14);
    float swell=s->rest[calf].y-s->p[calf].y;
    Vec other=sub(s->p[opposite],s->rest[opposite]);
    Vec above=sub(s->p[thigh],s->rest[thigh]);
    SolidStats single=measureSolid(s);
    // Stress all attachment regions together at two body proportions.
    float error=0,lowest=1,highest=1;
    for(int trial=0;trial<2;trial++){
        map->scene.height=trial?1.14f:.83f;map->scene.width=trial?.78f:1.22f;
        for(int k=0;k<2;k++){
            for(int n=0;n<PATH_COUNT;n++)
                map->snapshot.field.bank[k].path[n]=(TensilePath){.28f,620,1};
            for(int n=0;n<FIBRE_REGIONS;n++)map->snapshot.field.side[k][n].muscle.pull.z=.014f;
        }
        s=beginSolid(map);
        relaxSolid(s,7);
        SolidStats v=measureSolid(s);
        if(!(v.minJ>0&&v.volumeError>=0))return FALSE;
        if(v.volumeError>error)error=v.volumeError;
        if(v.minJ<lowest)lowest=v.minJ;
        if(v.maxJ>highest)highest=v.maxJ;
    }
    WCHAR msg[192];
    wsprintfW(msg,L"Fascicles: %d edges, calf %d um, opposite %d um, thigh %d um, J %d..%d permille, error %d ppm\r\n",
        s->links,(int)(swell*1.e6f),(int)(1.e6f*root(dot(other,other))),(int)(1.e6f*root(dot(above,above))),
        (int)(1000*lowest),(int)(1000*highest),(int)(error*1.e6f));
    logLine(msg);
    return swell>.0001f&&dot(other,other)<.01f*swell*swell&&dot(above,above)<.12f*swell*swell&&
        single.volumeError<.005f&&lowest>.65f&&highest<1.35f&&error<.01f;
}
BOOL solidTests(void){
    static DropMap map;
    map.scene.width=map.scene.height=1;map.sample=&map.snapshot;
    map.snapshot=(DropSample){0};
    BodySolid *s=beginSolid(&map);
    // Flood the shared corner indices from the pelvis, including every
    // joint. A visually closed mesh could still hide disconnected solids.
    static U8 reached[NODES];
    memset(reached,0,sizeof reached);
    reached[indexOf(0,0,19)]=1;
    int change;
    do{
        change=0;
        for(int i=0;i<s->count;i++){
            int *p=s->tet[i].i;
            int n=reached[p[0]]+reached[p[1]]+reached[p[2]]+reached[p[3]];
            if(!n||n==4)continue;
            for(int j=0;j<4;j++)reached[p[j]]=1;
            change++;
        }
    }while(change);
    for(int i=0;i<s->nodes;i++)if(!reached[s->active[i]])return FALSE;
    SolidStats rest=measureSolid(s);
    if(!(rest.minJ>.9999f&&rest.maxJ<1.0001f))return FALSE;
    Axes frame={{0,1,0},{-1,0,0},{0,0,1}};
    Binding pressure=bindSolid(vec(4.15f,.16f,27.31f),frame);
    Binding back=bindSolid(vec(3.71f,.16f,27.31f),frame);
    Vec d=vec(.005f,-.009f,.002f);
    pressSolid(s,&pressure,d);
    float before=dot(readSolid(s,&pressure),d);
    if(!(before>0&&dot(readSolid(s,&back),d)>0))return FALSE;
    relaxSolid(s,6);
    SolidStats after=measureSolid(s);
    if(!(after.minJ>.95f&&after.maxJ<1.05f&&after.volumeError<.001f&&
         dot(readSolid(s,&pressure),d)<before))return FALSE;
    map.snapshot.joint[0][1].shortening[1]=.18f;
    beginSolid(&map);
    relaxSolid(s,6);
    after=measureSolid(s);
    // The shortened thigh has to move laterally at mid-belly.
    int thigh=indexOf(3,2,14);
    if(!(s->p[thigh].y>s->rest[thigh].y&&after.minJ>.68f&&after.maxJ<1.32f))return FALSE;
    WCHAR msg[160];
    wsprintfW(msg,L"Connected volume: %d nodes, %d tets, quadriceps bulge %d um, scratch %u KiB\r\n",
        s->nodes,s->count,(int)(1.e6f*(s->p[thigh].y-s->rest[thigh].y)),(U32)(sizeof *s/1024));
    logLine(msg);
    return bundleTests(&map);
}
