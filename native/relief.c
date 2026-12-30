#include "mesh.h"

// Refine the contour fit inside the face. Each lattice point has a single
// unknown (depth in mm) shared by every camera. A patch is warped onto
// the existing curved surface before searching for horizontal parallax.
// Normalized correlation discards local exposure and contrast differences.
typedef struct {
    float u,v;
} UV;
typedef struct {
    UV uv[VIEW_TOTAL];
    float front,target,weight;
} Node;
typedef struct {
    Node grid[RELIEF_H][RELIEF_W];
    float lum[PHOTO_SIDE*PHOTO_SIDE];
} Work;
enum { RAD=2, OUTER=3, PATCH=(RAD*2+1)*(RAD*2+1), RANGE=5 };
typedef struct {
    float front[PATCH],fx[PATCH],fy[PATCH],power;
    int at[PATCH];
} Patch;
static float mag(float x){return x<0?-x:x;}
static float fade(float x){x=clamp(x,0,1);return x*x*(3-2*x);}
static float luminance(U32 c){return ((c>>16)+2*((c>>8)&255)+(c&255))*.25f;}
static float sampleLuma(const float *img,int k,float x,float y){
    float a=img[k]+x*(img[k+1]-img[k]);
    float b=img[k+PHOTO_SIDE]+x*(img[k+PHOTO_SIDE+1]-img[k+PHOTO_SIDE]);
    return a+y*(b-a);
}
static BOOL inside(UV p,float border){
    return p.u>border&&p.u<PHOTO_SIDE-border&&p.v>1&&p.v<PHOTO_SIDE-1;
}
static void projectGrid(Work *w,const Makeup *m,const FaceSurface *s,HeadSection row,void *context){
    const Projection *front=m->map;
    Projection small=*front;
    small.pixels=m->hairGuide;small.side=PHOTO_SIDE;small.gain=NULL;
    float eyeHeight=m->eye+3;
    for(int j=0;j<RELIEF_H;j++){
        float t=(float)(j-RELIEF_EYE)/RELIEF_SCALE;
        Vec arc[FIT_ARC+1];
        row(context,t,arc);
        Vec d=mul(surfaceAdjustment(s,t),1000);
        int segment=0;
        for(int i=0;i<=RELIEF_HALF;i++){
            float k=(float)i/RELIEF_HALF,ax=k*arc[FIT_ARC].x;
            while(segment<FIT_ARC-1&&arc[segment+1].x<ax)segment++;
            Vec a=arc[segment],b=arc[segment+1];
            float depth=a.y+(b.y-a.y)*(ax-a.x)/clamp(b.x-a.x,.001f,50);
            depth+=4*k*k*(1-k*k)*d.z;
            for(int sign=-1;sign<=1;sign+=2){
                Node *n=&w->grid[j][RELIEF_HALF+sign*i];
                float x=sign*(ax+k*k*(sign>0?d.x:d.y)),z=m->eye-t*eyeHeight;
                UV *uv=n->uv;
                frontUV(m,x,z,&uv[0].u,&uv[0].v);
                if(inside(uv[0],1))n->front=luminance(readPortrait(&small,uv[0].u,uv[0].v));
                if(s->yaw){
                    const Mark *q=m->source->guides[OBLIQUE_REF].point;
                    float u=s->u+((depth-s->eyeDepth)*s->sn-x*s->width*s->cs)*s->scale;
                    float tilt=(float)(q[1].y-q[0].y)/(q[1].x-q[0].x);
                    uv[1]=(UV){u,s->v+t*s->scale*m->length+tilt*(u-s->u)};
                }
                if(m->trace.rows)uv[2]=(UV){m->trace.edge[0]+(depth-80)*m->trace.rows/m->length,
                    m->map[2].v+t*m->trace.rows};
            }
        }
    }
}
// Reject grazing or self-occluded regions. Columns increase from the
// subject's far cheek to the near cheek (decreasing image coordinates).
// A sign reversal folds the reference patch behind a nearer surface.
static BOOL prepare(Patch *p,const Work *w,int j,int i,int view,float parallax,int radius){
    int index=0;
    float sum=0;
    for(int y=j-radius;y<=j+radius;y++){
        const Node *r=w->grid[y];
        if(r[i-radius].uv[view].u-r[i+radius].uv[view].u<.55f*radius)return FALSE;
        for(int x=i-radius;x<=i+radius;x++){
            const Node *n=r+x;
            UV at=n->uv[view];
            if(!inside(n->uv[0],1)||!inside(at,2+RANGE*parallax))return FALSE;
            if(x>i-radius&&at.u>=r[x-1].uv[view].u)return FALSE;
            // Keep the same sample budget on both scales. Check for a
            // fold even at the unsampled points in the wider footprint.
            if(radius==OUTER&&(mag((float)(y-j))==2||mag((float)(x-i))==2))continue;
            int u=(int)(at.u-.5f),v=(int)(at.v-.5f);
            p->at[index]=v*PHOTO_SIDE+u;
            p->fx[index]=at.u-.5f-u;p->fy[index]=at.v-.5f-v;
            p->front[index++]=n->front;sum+=n->front;
        }
    }
    p->power=0;
    for(int k=0;k<PATCH;k++){
        p->front[k]-=sum/PATCH;
        p->power+=p->front[k]*p->front[k];
    }
    return p->power>PATCH*6.25f;
}
// Combine two independent depth measurements without privileging the
// order of the cameras. Retain the more reliable one when they conflict.
// A tie at incompatible depths is poor evidence for *either* surface.
static void fuse(Node *n,float mm,float weight){
    if(n->weight>0){
        float miss=mag(n->target/n->weight-mm);
        float reject=fade((miss-.8f)/2.2f);
        float preference=clamp((n->weight-weight)*2,-1,1);
        float keep=1-reject*(.92f-.82f*clamp(preference,0,1));
        weight*=1-reject*(.92f-.82f*clamp(-preference,0,1));
        n->target*=keep;
        n->weight*=keep;
    }
    n->target+=mm*weight;n->weight+=weight;
}
static float correlation(const Patch *p,const float *light,float shift){
    float sum=0,sum2=0,xy=0;
    for(int k=0;k<PATCH;k++){
        float x=p->fx[k]+shift;
        int dx=(int)x;
        if(x<dx)dx--;
        float b=sampleLuma(light,p->at[k]+dx,x-dx,p->fy[k]);
        sum+=b;sum2+=b*b;xy+=p->front[k]*b;
    }
    float variance=sum2-sum*sum/PATCH;
    if(variance<PATCH*5||variance>p->power*9||p->power>variance*9)return -1;
    return clamp(xy/root(p->power*variance),-1,1);
}
static float measure(const Patch *p,const float *light,float parallax,float *depth){
    float score[2*RANGE+1];
    int peak=0;
    for(int i=0;i<COUNT(score);i++){
        score[i]=correlation(p,light,(i-RANGE)*parallax);
        if(score[i]>score[peak])peak=i;
    }
    if(!peak||peak==2*RANGE||score[peak]<.74f)return 0;
    float rival=-1;
    for(int j=0;j<COUNT(score);j++)
        if(mag((float)(j-peak))>2&&score[j]>rival)rival=score[j];
    // Sub-millimetre interpolation only for a well-localized interior
    // maximum. Repeated marks and a flat response give no depth cue.
    float a=score[peak-1],b=score[peak],c=score[peak+1];
    if(a<0||c<0||2*b-a-c<.004f||b-rival<.035f)return 0;
    *depth=peak-RANGE+clamp(.5f*(c-a)/(2*b-a-c),-.5f,.5f);
    return fade((b-.74f)/.20f)*fade((b-rival-.035f)/.16f);
}
static void gather(Work *w,FaceSurface *s,const Makeup *m,int view){
    float parallax=view==1?s->sn*s->scale:m->trace.rows/m->length;
    const U32 *photo=getPhoto(view==1?m->source->oblique:m->source->side);
    if(!photo||!m->map[view].pixels||parallax<.14f||parallax>1.6f)return;
    for(int y=0;y<PHOTO_SIDE;y++)for(int x=0;x<PHOTO_SIDE;x++)
        w->lum[y*PHOTO_SIDE+x]=luminance(photo[y*PHOTO_SIDE+(m->map[view].mirror?PHOTO_SIDE-1-x:x)]);
    for(int j=OUTER;j<RELIEF_H-OUTER;j++)for(int i=OUTER;i<RELIEF_W-OUTER;i++){
        if(view==2&&i<=RELIEF_HALF+OUTER)continue;
        if(mag((float)(i-RELIEF_HALF))<OUTER)continue;
        Patch p;
        if(!prepare(&p,w,j,i,view,parallax,OUTER))continue;
        float mm=0,weight=measure(&p,w->lum,parallax,&mm);
        if(weight<.055f)continue;
        // Recheck the interior of a successful patch. If the texture
        // belongs to a nearby lip or eyelash, it will leave the smaller
        // footprint or predict a different parallax.
        float local=0,small=0;
        if(prepare(&p,w,j,i,view,parallax,RAD))small=measure(&p,w->lum,parallax,&local);
        float conflict=fade((mag(mm-local)-.5f)/1.5f);
        weight*=.78f+small*(.22f-.92f*conflict);
        mm+=(local-mm)*.45f*small*(1-conflict);
        if(weight<.055f)continue;
        fuse(&w->grid[j][i],mm,weight);
        s->matched[view-1]++;
    }
}
void fitRelief(FaceSurface *s,const Makeup *m,HeadSection row,void *context){
    if(!m->hairGuide)return;
    Work *w=allocate(sizeof *w);
    memset(w,0,sizeof *w);
    projectGrid(w,m,s,row,context);
    if(s->yaw)gather(w,s,m,1);
    if(s->rows[2])gather(w,s,m,2);
    if(s->matched[0]+s->matched[1]>=40){
        // Screened Poisson smoothing. Weak symmetry fills the unobserved
        // cheek, while a zero prior prevents drift on untextured skin.
        float (*h)[RELIEF_W]=s->relief;
        // A finer lattice needs a smaller screened term per node to
        // maintain a similar physical radius of influence. Alternating
        // sweep direction prevents a small left-right bias at low counts.
        for(int pass=0;pass<44;pass++){
            for(int j=1;j<RELIEF_H-1;j++)for(int i=1;i<RELIEF_W-1;i++){
                int y=pass&1?RELIEF_H-1-j:j,x=pass&1?RELIEF_W-1-i:i;
                const Node *n=&w->grid[y][x];
                float nearSum=h[y][x-1]+h[y][x+1]+h[y-1][x]+h[y+1][x];
                float symmetry=.071f*(1-.75f*fade(n->weight));
                float prior=symmetry*h[y][RELIEF_W-1-x];
                float d=(nearSum+prior+.32f*n->target)/(4.04f+symmetry+.32f*n->weight);
                h[y][x]=clamp(d,-2.4f,2.4f);
            }
        }
        // Diffuse isolated high responses across a few neighbours. Skin
        // between matched features should not inherit individual dimples.
        for(int pass=0;pass<9;pass++){
            for(int j=1;j<RELIEF_H-1;j++)for(int i=1;i<RELIEF_W-1;i++)
                w->grid[j][i].target=.28f*h[j][i]+.18f*(h[j][i-1]+h[j][i+1]+h[j-1][i]+h[j+1][i]);
            for(int j=1;j<RELIEF_H-1;j++)for(int i=1;i<RELIEF_W-1;i++)
                h[j][i]=w->grid[j][i].target;
        }
    }
    release(w);
}
static float spline(float a,float b,float c,float d,float u){
    return (a+4*b+c+u*(3*(c-a)+u*(3*(a-2*b+c)+u*(d-a+3*(b-c)))))/6;
}
float depthCorrection(const FaceSurface *s,float fraction,float height){
    float x=(1+fraction)*RELIEF_HALF,y=RELIEF_EYE+height*RELIEF_SCALE;
    if(x<1||x>=RELIEF_W-2||y<1||y>=RELIEF_H-2)return 0;
    int i=(int)x,j=(int)y;
    float patch[4];
    for(int k=0;k<4;k++){
        const float *r=s->relief[j+k-1]+i;
        patch[k]=spline(r[-1],r[0],r[1],r[2],x-i);
    }
    return .001f*spline(patch[0],patch[1],patch[2],patch[3],y-j);
}

// A displaced, relit synthetic patch with a known parallax. Test both
// signs, then require the same matcher to reject a textureless patch.
BOOL reliefTest(void){
    Node a={0},b={0},c={0};
    fuse(&a,2,.9f);fuse(&a,-2,.15f);
    fuse(&b,-2,.15f);fuse(&b,2,.9f);
    fuse(&c,2,.9f);fuse(&c,-2,.9f);
    if(a.weight<=.6f||a.target/a.weight<1.85f||c.weight>.2f||
       mag(a.weight-b.weight)>.00001f||mag(a.target-b.target)>.00001f)return FALSE;
    static float rows[7*PHOTO_SIDE];
    Patch p={0};
    for(int j=0;j<PATCH;j++){
        int x=j%5,y=j/5;
        p.at[j]=y*PHOTO_SIDE+20+x;
        p.front[j]=(float)((7*x*x+11*y+17*x*y)%47-22);
    }
    float mean=0;
    for(int i=0;i<PATCH;i++)mean+=p.front[i];
    for(int i=0;i<PATCH;i++){p.front[i]-=mean/PATCH;p.power+=p.front[i]*p.front[i];}
    for(int sign=-1;sign<=1;sign+=2){
        for(int i=0;i<COUNT(rows);i++)rows[i]=120;
        for(int i=0;i<PATCH;i++)rows[p.at[i]+sign]=120+1.4f*p.front[i];
        float d=0;
        if(!measure(&p,rows,.5f,&d)||mag(d-2*sign)>.25f)return FALSE;
    }
    memset(rows,0,sizeof rows);
    float d=0;
    return !measure(&p,rows,.5f,&d);
}
