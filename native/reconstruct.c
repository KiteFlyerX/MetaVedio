#include "mesh.h"
#include "fit.h"

// No camera, light, expression, pose or texture LOD enters this key.
// Only fitted coefficients and displacement grids are cached, never image pointers.
typedef struct {
    U64 stamp,front;
    FaceSet refs;
    Shape shape;
    int cropped;
    FaceSurface fit;
} StoredFace;
static StoredFace cache[16];
static U64 generation;
void clearFaceCache(void){memset(cache,0,sizeof cache);generation=0;}
static BOOL equalBytes(const void *a,const void *b,int n){
    const U8 *u=a,*v=b;
    for(int j=0;j<n;j++)if(u[j]!=v[j])return FALSE;
    return TRUE;
}
static float magnitude(float v){return v<0?-v:v;}
static int absInt(int i){return i<0?-i:i;}
static float ease(float v){v=clamp(v,0,1);return v*v*(3-2*v);}
typedef struct {const U32 *pixels;int flip;} Image;
static U32 color(Image img,int x,int y){
    return img.pixels[256*limit(y,0,255)+limit(img.flip?255-x:x,0,255)];
}
static int contrast(U32 a,U32 b){
    return absInt((int)(a>>16)-(int)(b>>16))+absInt((int)((a>>8)&255)-(int)((b>>8)&255))+
        absInt((int)(a&255)-(int)(b&255));
}
// Search either side of an anatomical prior for a persistent border.
// Darkness alone is a poor cue on hair, stubble, ears and bright skin.
static float border(Image img,float at,int y,int dir,int radius,float *weight){
    *weight=0;
    int center=(int)at;
    if(!img.pixels||center<radius+5||center>250-radius||y<3||y>252)return at;
    float best=0,found=at,scores[29];
    if(radius<1||radius>14)return at;
    for(int x=center-radius;x<=center+radius;x++){
        int sum=0,smallest=800;
        for(int j=-1;j<=1;j++){
            int d=contrast(color(img,x-dir,y+j),color(img,x+dir,y+j));
            sum+=d;smallest=minI(smallest,d);
        }
        float value=(sum+smallest)*.25f;
        float proximity=1-.73f*magnitude(x+.5f-at)/radius;
        float score=proximity*value;
        scores[x-center+radius]=score;
        if(score>best){
            best=score;found=x+.5f;
            *weight=ease((value-42)/112)*clamp(proximity,0,1);
        }
    }
    // Neighbouring rows often straddle a source texel on a shallow
    // mandibular slope. Preserve fractional border position there.
    int k=(int)found-center+radius;
    if(best>0&&k>0&&k<2*radius){
        float a=scores[k-1],c=scores[k+1],bend=2*best-a-c;
        if(bend>.001f)found+=clamp(.5f*(c-a)/bend,-.5f,.5f);
    }
    return found;
}
// Measure the magnification of the oblique image independently. The chin
// ends where the far edge goes behind the jaw. Require a sustained run of
// foreground above and background below the crossing.
static float obliqueHeight(Image img,const Mark *p,float eye,float expected){
    int x=p[2].x-3,first=(int)(eye+.79f*expected),last=(int)(eye+1.19f*expected);
    if(x<15||x>227||last>=251)return expected;
    int best=0,which=0;
    for(int y=first;y<=last;y++){
        int count=0;
        for(int j=x-4;j<=x+4;j++){
            U32 bg=color(img,245,y);
            if(contrast(color(img,j,y-3),bg)>66&&contrast(color(img,j,y+2),bg)<40)count++;
        }
        if(count>best){which=y;best=count;}
    }
    return best>=5?which+.5f-eye:expected;
}
// Fit the supplied view instead of assuming that the image generator
// returned exactly 45 degrees. Compare pupil separation and the forward
// displacement of the nose at candidate yaws, allowing for mark noise.
static void solveView(FaceSurface *s,const Makeup *m,Image ob,HeadSection sampleRow,void *ctx){
    const Mark *f=m->source->guides[0].point,*q=m->source->guides[1].point;
    float frontHeight=f[11].y+.5f-m->map[0].v;
    float eyeY=(q[0].y+q[1].y+1)*.5f;
    float height=obliqueHeight(ob,q,eyeY,frontHeight);
    float separation=(f[1].x-f[0].x)*height/frontHeight;
    float mid=(q[0].x+q[1].x+1)*.5f,amount=q[2].x+.5f-mid;
    float tip=(m->eye-m->nose)/(m->eye+3);
    if(magnitude((q[2].y+.5f-eyeY)/height-tip)>.145f)return;
    Vec points[FIT_ARC+1];
    sampleRow(ctx,0,points);
    int pupil=0;
    for(int i=1;i<=FIT_ARC;i++)
        if(magnitude(points[i].x-m->eyeCenter)<magnitude(points[pupil].x-m->eyeCenter))pupil=i;
    s->eyeDepth=points[pupil].y;
    sampleRow(ctx,tip,points);
    float scale=height/m->length;
    float best=1.e6f;
    for(int angle=24;angle<=62;angle++){
        float sn=sine(angle*DEG),cs=cosine(angle*DEG);
        float u=(q[1].x-q[0].x)-cs*separation;
        float v=amount-sn*(points[0].y-s->eyeDepth)*scale;
        float cost=u*u+.37f*v*v+.022f*(angle-45)*(angle-45);
        if(cost<best){best=cost;s->yaw=angle;s->sn=sn;s->cs=cs;}
    }
    if(best>84||separation<19||scale<.27f||scale>1.6f){s->yaw=0;return;}
    s->scale=scale;s->v=eyeY;s->u=mid;
    s->tilt=(float)(q[1].y-q[0].y)/(q[1].x-q[0].x);
}
// Each row constrains two widths (front) and a support plane (oblique).
// Once the profile has fixed the medial depth, the oblique residual can
// be shared between width and cheek relief instead of moving the nose.
typedef struct {Vec target,normal,weight;} ContourRow;
static ContourRow observe(const Makeup *m,FaceSurface *s,Image front,Image ob,float t,Vec *arc){
    const Mark *p=m->source->guides[0].point;
    float eye=m->map[0].v,height=p[11].y+.5f-eye,scale=height/m->length;
    float radius=arc[FIT_ARC].x;
    float width=radius*s->width*scale*.944f;
    float fade=ease((t+.15f)/.33f)*ease((.985f-t)/.225f);
    float halves[2],confidence[2];
    for(int side=0;side<2;side++){
        int dir=side?1:-1;
        float w,u=m->map[0].u;
        float x=border(front,u+dir*width,(int)(eye+height*t),dir,limit((int)(height*.135f),6,14),&w);
        float measured=dir*(x-u);
        // Both cheek and jaw guides constrain their own side. Keep the
        // cheek prior soft since a visible ear can widen its outline.
        for(int j=2+side;j<=5;j+=2){
            float reach=(j<4?.11f:.15f)*height;
            float pin=ease(1-magnitude(eye+t*height-p[j].y-.5f)/reach);
            if(j<4)pin*=.55f;
            float markWidth=dir*(p[j].x+.5f-u);
            measured+=pin*(markWidth-measured);
            w+=pin*(1-w);
        }
        float correction=clamp(measured-width,-6,6);
        halves[side]=clamp(correction/(.944f*scale*s->width),-6,6);
        confidence[side]=fade*w;
    }
    if(confidence[0]+confidence[1]>.3f)s->rows[0]++;
    ContourRow o={vec(halves[0],halves[1],0),{0},vec(confidence[0],confidence[1],0)};
    if(!s->yaw||t<-.08f||t>.93f)return o;
    // Determine which part of the existing curved cross section touches
    // the far outline. Its derivative is the linearized projection normal.
    float support=-1000,dx=0,dy=0;
    for(int j=0;j<=FIT_ARC;j++){
        float x=arc[j].x,y=arc[j].y;
        float projected=x*s->width*s->cs+(y-s->eyeDepth)*s->sn;
        if(projected>support){
            support=projected;
            float k=x/radius;
            dx=s->width*s->cs*k*k;
            dy=s->sn*4*k*k*(1-k*k);
        }
    }
    const Mark *q=m->source->guides[1].point;
    float w,expect=s->u+support*s->scale;
    float v=s->v+t*s->scale*m->length+s->tilt*(expect-s->u);
    float observed=border(ob,expect,(int)v,1,11,&w);
    float pin=ease(1-magnitude(v-q[3].y-.5f)/9);
    float difference=observed-expect+pin*(q[3].x+.5f-observed);
    o.normal=vec(.20f*dx,.80f*dx,dy);
    o.target.z=clamp(difference/s->scale,-6,6);
    o.weight.z=fade*(w+(1-w)*pin)*ease((dx+dy-.12f)/.4f);
    if(o.weight.z>.1f)s->rows[1]++;
    return o;
}
// A strand of hair or the edge of an ear can score higher than the
// outline for a few rows. Penalize isolated jumps in relief, not a steady
// slope down the cheek. Missing neighbours supply no evidence either way.
static float consistency(float before,float at,float after,float w0,float w1){
    float miss=magnitude(.5f*(before+after)-at);
    return 1-.88f*ease((miss-1.25f)/2.75f)*ease((w0+w1-.5f)/.75f)*ease(w0*w1*15);
}
static void solve(const Makeup *m,FaceSurface *s,const Shape *shape,HeadSection sampleRow,void *context){
    const FaceSet *set=m->source;
    Image front={m->hairGuide,set->guides[0].mirror},ob={getPhoto(set->oblique),set->guides[1].mirror};
    s->width=shape->face?shape->face*.01f:(m->cropped?1.012f:.97f);
    s->rows[2]=m->trace.rows?m->trace.rows+1:0;
    if(m->map[1].pixels&&ob.pixels)solveView(s,m,ob,sampleRow,context);
    ContourRow rows[FIT_ROWS]={0};
    for(int j=1;j<FIT_ROWS-1;j++){
        Vec arc[FIT_ARC+1];
        float t=1.2f*j/(FIT_ROWS-1)-.2f;
        sampleRow(context,t,arc);
        rows[j]=observe(m,s,front,ob,t,arc);
    }
    if(s->rows[1]<9){s->yaw=0;s->rows[1]=0;}
    if(s->rows[0]<9)s->rows[0]=0;
    Vec prior[FIT_ROWS];
    for(int j=0;j<FIT_ROWS;j++)prior[j]=rows[j].weight;
    for(int j=2;j<FIT_ROWS-2;j++){
        Vec a=rows[j-2].target,b=rows[j].target,c=rows[j+2].target;
        Vec u=prior[j-2],v=prior[j+2];
        rows[j].weight.x*=consistency(a.x,b.x,c.x,u.x,v.x);
        rows[j].weight.y*=consistency(a.y,b.y,c.y,u.y,v.y);
        rows[j].weight.z*=consistency(a.z,b.z,c.z,u.z,v.z);
    }
    // Damped relaxation of the weighted least squares problem. A zero
    // prior, vertical smoothness and left/right symmetry regularize gaps.
    // Scale the vertical penalty with the inverse squared row spacing.
    for(int pass=0;pass<36;pass++)for(int j=1;j<FIT_ROWS-1;j++){
        ContourRow o=rows[j];
        Vec a=s->delta[j],adj=add(s->delta[j-1],s->delta[j+1]);
        Vec gradient=sub(mul(adj,1.73f),mul(a,3.78f));
        if(s->rows[0]){
            gradient.x+=o.weight.x*(o.target.x-a.x);
            gradient.y+=o.weight.y*(o.target.y-a.y);
        }
        gradient.x+=.46f*(a.y-a.x);gradient.y+=.46f*(a.x-a.y);
        if(s->yaw)gradient=add(gradient,mul(o.normal,1.6f*o.weight.z*(o.target.z-dot(a,o.normal))));
        Vec value=add(a,mul(gradient,.122f));
        s->delta[j]=vec(clamp(value.x,-4.5f,4.5f),clamp(value.y,-4.5f,4.5f),clamp(value.z,-5,5));
    }
    // The silhouette search is quantised to analysis texels. Do not
    // imprint its stair steps as horizontal stripes on the cheek normals.
    for(int n=0;n<9;n++){
        Vec last=s->delta[0];
        for(int j=1;j<FIT_ROWS-1;j++){
            Vec old=s->delta[j];
            s->delta[j]=add(mul(old,.5f),mul(add(last,s->delta[j+1]),.25f));
            last=old;
        }
    }
}
const FaceSurface *reconstruct(const Makeup *m,const Shape *shape,HeadSection sampleRow,
                               HeadGrid sampleGrid,void *context){
    StoredFace *slot=cache;
    for(int i=0;i<COUNT(cache);i++){
        StoredFace *entry=cache+i;
        if(entry->front==m->frontId&&entry->cropped==m->cropped&&
            equalBytes(m->source,&entry->refs,sizeof entry->refs)&&equalBytes(shape,&entry->shape,sizeof *shape)){
            entry->stamp=++generation;
            return &entry->fit;
        }
        if(entry->stamp<slot->stamp)slot=entry;
    }
    memset(slot,0,sizeof *slot);
    slot->stamp=++generation;slot->front=m->frontId;slot->refs=*m->source;slot->shape=*shape;slot->cropped=m->cropped;
    solve(m,&slot->fit,shape,sampleRow,context);
    if(slot->fit.yaw||slot->fit.rows[SIDE_REF])fitRelief(&slot->fit,m,sampleGrid,context);
    return &slot->fit;
}
Vec surfaceAdjustment(const FaceSurface *fit,float t){
    if(!fit||t<=-.2f||t>=1)return vec(0,0,0);
    float row=(t+.2f)*(FIT_ROWS-1)/1.2f;
    int j=limit((int)row,0,FIT_ROWS-2);
    float u=row-j;
    // Uniform cubic B-spline. C2 continuity rounds noisy jaw samples
    // without introducing corners between adjacent active constraints.
    float v=1-u;
    Vec a=mul(fit->delta[maxI(j-1,0)],v*v*v);
    Vec b=mul(fit->delta[j],4-6*u*u+3*u*u*u);
    Vec c=mul(fit->delta[j+1],4-6*v*v+3*v*v*v);
    Vec d=mul(fit->delta[minI(j+2,FIT_ROWS-1)],u*u*u);
    return mul(add(add(a,b),add(c,d)),.001f/6);
}
