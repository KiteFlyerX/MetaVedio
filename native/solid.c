#include "solid.h"

// The arms share the lateral faces of the thorax. The legs share
// separate patches of the pelvis, leaving the medial thighs independent.
// The same low-to-high diagonal is used on both sides of every cell face.
enum { NX=35, NY=5, NZ=36, PLANE=NX*NY, NODES=PLANE*NZ, CELLS=1200 };
typedef struct { int i[4]; } Tet;
struct BodySolid {
    Tet tet[6*CELLS];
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
BodySolid *beginSolid(const DropMap *map){
    static BodySolid s;
    if(!s.count)connect(&s);
    float dx=.046f*map->scene.width,dy=.047f*map->scene.width,dz=.05f*map->scene.height;
    s.sixVolume=dx*dy*dz;
    const DropSample *f=map->sample;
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
    return TRUE;
}
