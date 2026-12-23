#include "tumble.h"

// Each compressed region owns a small lattice in contact space. Lengths
// here are measured in half-radii, so the signed rest determinant is 1.
// All cubes share the same face diagonals. Each row walks three edges
// from the minimum to the maximum corner of a cube (six permutations).
enum { X=1, Y=GEL_EDGE, Z=GEL_EDGE*GEL_EDGE };
static const int order[6][3]={{X,Y,Z},{Y,Z,X},{Z,X,Y},{X,Z,Y},{Y,X,Z},{Z,Y,X}};
static Vec rest(int i){return vec((float)(i%Y-2),(float)(i/Y%Y-2),(float)(i/Z-2));}

static float volume(Vec *p,const float *inv,int rootNode,int perm){
    const int *d=order[perm];
    int a=rootNode,b=a+d[0],c=b+d[1],e=c+d[2];
    Vec u=sub(p[b],p[a]),v=sub(p[c],p[a]),w=sub(p[e],p[a]);
    Vec gb=cross(v,w),gc=cross(w,u),ge=cross(u,v);
    float det=dot(gb,u),sign=perm<3?1.f:-1.f;
    if(inv){
        Vec ga=mul(add(gb,add(gc,ge)),-1);
        float denom=inv[a]*dot(ga,ga)+inv[b]*dot(gb,gb)+inv[c]*dot(gc,gc)+inv[e]*dot(ge,ge);
        // Mobility is low at the contact patch and vanishes at the bone.
        float lambda=.87f*(sign-det)/(.00001f+denom);
        p[a]=add(p[a],mul(ga,inv[a]*lambda));
        p[b]=add(p[b],mul(gb,inv[b]*lambda));
        p[c]=add(p[c],mul(gc,inv[c]*lambda));
        p[e]=add(p[e],mul(ge,inv[e]*lambda));
    }
    return det*sign;
}
static void edge(Vec *p,const float *inv,int a,int b){
    Vec v=sub(p[b],p[a]);
    float length=root(dot(v,v));
    Vec corr=mul(v,.15f*(length-1)/(length*(inv[a]+inv[b])+.00001f));
    p[a]=add(p[a],mul(corr,inv[a]));
    p[b]=sub(p[b],mul(corr,inv[b]));
}
// Quasi-static solve at the sampled instant. The inertial depth, fascia
// and slip history are integrated with the body even when frames are skipped.
void solveGel(Gel *g,const Cushion *q){
    Vec z=q->normal,x=unit(cross(z,z.x*z.x<.8f?vec(1,0,0):vec(0,1,0)));
    g->basis=(Axes){x,cross(z,x),z};
    Vec drag=projectAxes(&g->basis,mul(q->drag,2/q->radius));
    drag.z=0;
    Vec *p=g->offset;
    float inv[GEL_POINTS];
    for(int i=0;i<GEL_POINTS;i++){
        Vec r=rest(i);
        float radial=1/(1+.22f*(r.x*r.x+r.y*r.y));
        float layer=r.z==-2?q->skin:r.z==-1?q->fascia:q->depth;
        float load=clamp((1-r.z)/3,0,1)*radial;
        Vec move=mul(add(drag,vec(0,0,2*layer/q->radius)),load);
        p[i]=add(r,move);
        inv[i]=r.z>=1?0:r.z==-2?1-radial:r.z==0?.32f:1;
    }
    for(int pass=0;pass<18;pass++){
        if(pass<4)for(int i=0;i<GEL_POINTS;i++){
            if(i%Y)edge(p,inv,i-X,i);
            if(i/Y%Y)edge(p,inv,i-Y,i);
            if(i/Z)edge(p,inv,i-Z,i);
        }
        for(int j=0;j<GEL_TETS;j++){
            int n=pass&1?GEL_TETS-1-j:j,k=n/6;
            int a=k%4+(k/4%4)*Y+k/16*Z;
            volume(p,inv,a,n%6);
        }
    }
    g->minVolume=2;g->maxVolume=g->volume=g->bulge=0;
    for(int k=0;k<64;k++)for(int j=0;j<6;j++){
        float ratio=volume(p,NULL,k%4+(k/4%4)*Y+k/16*Z,j);
        if(ratio<g->minVolume)g->minVolume=ratio;
        if(ratio>g->maxVolume)g->maxVolume=ratio;
        g->volume+=ratio/GEL_TETS;
    }
    for(int i=0;i<GEL_POINTS;i++){
        Vec r=rest(i),v=sub(p[i],r);
        float radial=(v.x*r.x+v.y*r.y)*(.5f*q->radius)/root(.001f+r.x*r.x+r.y*r.y);
        if(radial>g->bulge)g->bulge=radial;
        p[i]=rotateAxes(&g->basis,mul(v,.5f*q->radius));
    }
}

static void rankPair(float *u,int *i,int a,int b){
    if(u[a]<u[b]){
        float v=u[a];u[a]=u[b];u[b]=v;
        int j=i[a];i[a]=i[b];i[b]=j;
    }
}
// Sort fractional coordinates to select exactly the tetrahedron containing
// the material point. Differentiating its barycentric interpolant also
// supplies all three columns of the displacement gradient. Extend by the
// closest boundary value, then fade smoothly to zero outside the lattice.
static Vec interpolate(const Gel *g,Vec d,float radius,Vec *gradient){
    float size=2/radius;
    Vec a=projectAxes(&g->basis,mul(d,size));
    float f[]={a.x+2,a.y+2,a.z+2};
    Vec axes[]={g->basis.right,g->basis.front,g->basis.up};
    const int stride[]={X,Y,Z};
    int cell=0,i[]={0,1,2};
    for(int j=0;j<3;j++){
        if(f[j]<0||f[j]>4)axes[j]=vec(0,0,0);
        float u=clamp(f[j],0,4);
        int h=minI(3,(int)u);
        cell+=h*stride[j];f[j]=u-h;
    }
    rankPair(f,i,0,1);rankPair(f,i,1,2);rankPair(f,i,0,1);
    Vec change=g->offset[cell];
    gradient[0]=gradient[1]=gradient[2]=vec(0,0,0);
    for(int j=0;j<3;j++){
        int next=cell+stride[i[j]];
        Vec shift=sub(g->offset[next],g->offset[cell]),axis=mul(axes[i[j]],size);
        change=add(change,mul(shift,f[j]));
        gradient[0]=add(gradient[0],mul(shift,axis.x));
        gradient[1]=add(gradient[1],mul(shift,axis.y));
        gradient[2]=add(gradient[2],mul(shift,axis.z));
        cell=next;
    }
    return change;
}
void warpGel(const DropMap *map,Vec base,Vec *out,Vec *normal){
    const DropSample *f=map->sample;
    Vec x={1,0,0},y={0,1,0},z={0,0,1};
    for(int k=0;k<map->count;k++){
        int j=map->active[k];
        Vec d=sub(base,f->pos[j]),grad[3];
        float r=f->pad[j].radius,r2=dot(d,d)/(r*r);
        if(r2>=3.24f)continue;
        float u=clamp((3.24f-r2)/2.24f,0,1),w=u*u*(3-2*u);
        Vec slope=mul(d,-12*u*(1-u)/(2.24f*r*r));
        Vec change=interpolate(map->gel+j,d,r,grad);
        *out=add(*out,mul(change,w));
        x=add(x,add(mul(grad[0],w),mul(change,slope.x)));
        y=add(y,add(mul(grad[1],w),mul(change,slope.y)));
        z=add(z,add(mul(grad[2],w),mul(change,slope.z)));
    }
    // Use the cofactor of the combined field including the blend gradient.
    *normal=unit(add(mul(cross(y,z),normal->x),add(mul(cross(z,x),normal->y),mul(cross(x,y),normal->z))));
}

BOOL volumeDropTests(void){
    static DropMap map;
    map.sample=&map.snapshot;map.count=1;
    Cushion *q=map.snapshot.pad;
    Gel *g=map.gel;
    Vec n=unit(vec(.36f,-.5f,.62f)),side=unit(cross(n,vec(0,1,0)));
    float low=1,high=1,error=0;
    for(int k=0;k<=18;k++){
        float depth=.001f*k;
        *q=(Cushion){.radius=.1f,.normal=n,.drag=mul(side,.34f*depth),.skin=depth,.fascia=.91f*depth,.depth=.76f*depth};
        solveGel(g,q);
        if(g->minVolume<low)low=g->minVolume;
        if(g->maxVolume>high)high=g->maxVolume;
        float diff=g->volume-1;
        if(diff*diff>error)error=diff*diff;
        if(!(g->minVolume>.65f&&g->maxVolume<1.35f&&diff*diff<.0004f))return FALSE;
        Vec p=mul(n,-q->radius),out=p,normal=n;
        warpGel(&map,p,&out,&normal);
        Vec miss=sub(sub(out,p),add(mul(n,depth),q->drag));
        if(dot(miss,miss)>1.e-11f||dot(normal,normal)<.9999f)return FALSE;
        if(k&&!g->bulge)return FALSE;
    }
    // Two probes straddling a shared face and two in one tet, checking
    // continuity and the deformed normal against the finite difference.
    for(int k=0;k<6;k++){
        Vec local={0};
        for(int j=0;j<3;j++){
            float u=.042f-.011f*j;
            if(order[k][j]==X)local.x=u;
            if(order[k][j]==Y)local.y=u;
            if(order[k][j]==Z)local.z=u;
        }
        local.z-=.10f;
        Vec p=rotateAxes(&g->basis,local),a=p,b=add(p,mul(side,.0001f)),na=n,nb=n;
        warpGel(&map,p,&a,&na);warpGel(&map,b,&b,&nb);
        float v=dot(na,unit(sub(b,a)));
        if(v*v>.00001f)return FALSE;
        Vec u=vec(.022f,.022f,-.09f);
        a=rotateAxes(&g->basis,u);u.x+=.000001f;b=rotateAxes(&g->basis,u);
        warpGel(&map,a,&a,&na);warpGel(&map,b,&b,&nb);
        if(dot(sub(a,b),sub(a,b))>4.e-12f)return FALSE;
    }
    // Overlapping pads deform the same point. Their combined normal
    // should remain perpendicular to the two warped tangent vectors.
    map.active[1]=1;map.count=2;
    map.snapshot.pos[1]=mul(side,.02f);
    map.snapshot.pad[1]=*q;map.snapshot.pad[1].normal=unit(add(n,mul(side,.23f)));
    solveGel(map.gel+1,map.snapshot.pad+1);
    Vec probe=rotateAxes(&g->basis,vec(.014f,.034f,-.112f));
    Vec a=probe,na=n;
    warpGel(&map,probe,&a,&na);
    for(int i=0;i<2;i++){
        Vec b=add(probe,mul(i?g->basis.right:g->basis.front,.00004f)),nb=n;
        warpGel(&map,b,&b,&nb);
        float v=dot(na,unit(sub(b,a)));
        if(!(v*v<.00004f))return FALSE;
    }
    WCHAR msg[160];
    wsprintfW(msg,L"Gel: %d tets, local J %d..%d permille, max total error %d ppm, peak bulge %d um\r\n",
        GEL_TETS,(int)(low*1000),(int)(high*1000),(int)(root(error)*1000000),(int)(g->bulge*1000000));
    logLine(msg);
    return TRUE;
}
