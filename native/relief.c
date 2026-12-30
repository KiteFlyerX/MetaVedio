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
    float front,target,weight,response,trust;
    int hidden;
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
float registrationShift(const FaceSurface *s,int view,float t){
    float y=RELIEF_EYE+t*RELIEF_SCALE;
    if(y<=0||y>=RELIEF_H-1)return 0;
    const float *p=s->shift[view-1]+(int)y;
    return p[0]+(y-(int)y)*(p[1]-p[0]);
}
void obliqueUV(const FaceSurface *s,float length,float x,float depth,float t,float *u,float *v){
    *u=s->u+((depth-s->eyeDepth)*s->sn-x*s->width*s->cs)*s->scale;
    *v=s->v+t*s->scale*length+s->tilt*(*u-s->u)+registrationShift(s,OBLIQUE_REF,t);
}
// A positive local slope is insufficient to see behind a nearer fold.
// Walk from the camera-facing temple, keeping the silhouette so far.
static void visibleRow(Node *row,int view){
    float edge=-1.e6f;
    for(int i=RELIEF_W-1;i>=0;i--){
        float u=row[i].uv[view].u;
        if(u>edge)edge=u;else row[i].hidden|=1<<view;
    }
}
static void projectGrid(Work *w,const Makeup *m,const FaceSurface *s,HeadGrid row,void *context){
    const Projection *front=m->map;
    Projection small=*front;
    small.pixels=m->hairGuide;small.side=PHOTO_SIDE;small.gain=NULL;
    float eyeHeight=m->eye+3;
    for(int j=0;j<RELIEF_H;j++){
        float t=(float)(j-RELIEF_EYE)/RELIEF_SCALE;
        Vec samples[RELIEF_W];
        row(context,s,t,samples);
        for(int i=0;i<RELIEF_W;i++){
            Node *n=&w->grid[j][i];
            float x=samples[i].x,depth=samples[i].y,z=m->eye-t*eyeHeight;
            n->response=samples[i].z;
            UV *uv=n->uv;
            frontUV(m,x,z,&uv[0].u,&uv[0].v);
            if(inside(uv[0],1))n->front=luminance(readPortrait(&small,uv[0].u,uv[0].v));
            if(s->yaw)obliqueUV(s,m->length,x,depth,t,&uv[1].u,&uv[1].v);
            if(m->trace.rows)uv[2]=(UV){m->trace.edge[0]+(depth-80)*m->trace.rows/m->length,
                m->map[2].v+t*m->trace.rows};
        }
        if(s->yaw)visibleRow(w->grid[j],OBLIQUE_REF);
        if(m->trace.rows)visibleRow(w->grid[j],SIDE_REF);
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
            if(n->hidden&(1<<view))return FALSE;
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
    // Re-sample the correlation itself at quarter-mm steps. The
    // discrete maximum can be asymmetric across a bilinear texel edge.
    float z=(float)(peak-RANGE);
    for(int k=1;k<=2;k++){
        float step=k==1?.5f:.25f;
        float lo=correlation(p,light,(z-step)*parallax);
        float hi=correlation(p,light,(z+step)*parallax);
        if(lo>b&&lo>=hi){z-=step;b=lo;}
        else if(hi>b){z+=step;b=hi;}
        else if(k==2&&lo>=0&&hi>=0&&2*b-lo-hi>.0003f)
            z+=step*clamp(.5f*(hi-lo)/(2*b-lo-hi),-.5f,.5f);
    }
    *depth=z;
    return fade((b-.74f)/.20f)*fade((b-rival-.035f)/.16f);
}
// A small difference in head pitch or guide placement can move a feature
// vertically. Do not let the horizontal parallax solver explain that as
// depth. Fit one smooth bias per row from many separated matches. The
// fixed zero prior leaves rows without agreement on the original guides.
typedef struct {float sum,weight;} Vote;
static void verticalVote(Vote *v,const Patch *p,const float *light,float parallax){
    // A one-row offset must still leave both bilinear taps in bounds.
    for(int i=0;i<PATCH;i++)
        if(p->at[i]<PHOTO_SIDE||p->at[i]>=PHOTO_SIDE*(PHOTO_SIDE-2))return;
    float best[3]={-1,-1,-1},weight[3]={0};
    for(int i=0;i<3;i++){
        Patch shifted=*p;
        for(int k=0;k<PATCH;k++)shifted.at[k]+=(i-1)*PHOTO_SIDE;
        float d=0;
        weight[i]=measure(&shifted,light,parallax,&d);
        if(weight[i]>0)best[i]=correlation(&shifted,light,d*parallax);
    }
    int win=best[0]>best[1]?0:1;
    if(best[2]>best[win])win=2;
    if(weight[win]<.15f)return;
    float z=(float)(win-1),score=best[win];
    float w=weight[win];
    if(win==1&&best[0]>=0&&best[2]>=0){
        float bend=2*score-best[0]-best[2];
        if(bend<.008f)return;
        z=clamp(.5f*(best[2]-best[0])/bend,-.5f,.5f);
    }else if(win!=1){
        w*=fade((score-best[1])/.055f)*fade((score-best[2-win])/.075f);
        if(best[1]<0)w*=.45f;
    }
    v->sum+=w*z;
    v->weight+=w;
}
static float rowOffset(const Vote *votes,int j){
    float sum=0,total=0;
    for(int k=maxI(0,j-14);k<=minI(RELIEF_H-1,j+14);k++){
        float d=(j-k)/15.f,w=(1-d*d)*(1-d*d);
        sum+=w*votes[k].sum;total+=w*votes[k].weight;
    }
    return fade(total/3)*fade(j*.1f)*fade((RELIEF_H-1-j)*.1f)*sum/(total+1.35f);
}
static void registerRows(Work *w,FaceSurface *s,int view,float parallax){
    Vote votes[RELIEF_H]={0};
    for(int j=OUTER;j<RELIEF_H-OUTER;j+=2)for(int i=OUTER;i<RELIEF_W-OUTER;i+=3){
        if(view==SIDE_REF&&i<=RELIEF_HALF+OUTER)continue;
        if(mag((float)(i-RELIEF_HALF))<OUTER)continue;
        Patch p;
        if(prepare(&p,w,j,i,view,parallax,OUTER))verticalVote(votes+j,&p,w->lum,parallax);
    }
    for(int j=0;j<RELIEF_H;j++){
        float dy=rowOffset(votes,j);
        s->shift[view-1][j]=dy;
        for(int i=0;i<RELIEF_W;i++)w->grid[j][i].uv[view].v+=dy;
    }
}
static void gather(Work *w,FaceSurface *s,const Makeup *m,int view){
    float parallax=view==1?s->sn*s->scale:m->trace.rows/m->length;
    const U32 *photo=getPhoto(view==1?m->source->oblique:m->source->side);
    if(!photo||!m->map[view].pixels||parallax<.14f||parallax>1.6f)return;
    for(int y=0;y<PHOTO_SIDE;y++)for(int x=0;x<PHOTO_SIDE;x++)
        w->lum[y*PHOTO_SIDE+x]=luminance(photo[y*PHOTO_SIDE+(m->map[view].mirror?PHOTO_SIDE-1-x:x)]);
    registerRows(w,s,view,parallax);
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
static void refineDepth(Work *w,FaceSurface *s){
    // Robust data term on *rendered* displacement, in mm. A sample with
    // response J contributes J*d to the RHS and J^2 to the diagonal.
    // First let neighbours establish their slope. Then suppress outliers
    // against that shared shape instead of blurring every feature equally.
    float (*h)[RELIEF_W]=s->relief;
    for(int pass=0;pass<44;pass++){
        if(pass==12||pass==24||pass==36){
            float scale=pass==12?2.1f:1.35f;
            for(int y=1;y<RELIEF_H-1;y++)for(int x=1;x<RELIEF_W-1;x++){
                Node *n=&w->grid[y][x];
                if(n->weight<=0)continue;
                float centre=.25f*(h[y][x-1]+h[y][x+1]+h[y-1][x]+h[y+1][x]);
                float error=(n->target/n->weight-n->response*centre)/scale;
                n->trust=1/(1+error*error);
            }
        }
        for(int j=1;j<RELIEF_H-1;j++)for(int i=1;i<RELIEF_W-1;i++){
            int y=pass&1?RELIEF_H-1-j:j,x=pass&1?RELIEF_W-1-i:i;
            const Node *n=&w->grid[y][x];
            float nearSum=h[y][x-1]+h[y][x+1]+h[y-1][x]+h[y+1][x];
            float jac=n->response;
            float k=.49f*jac*(pass<12?1:n->trust);
            float strength=k*jac*n->weight;
            // A measured but stiff cheek is still observed. Basing the
            // mirror prior on J^2 would erase its individual asymmetry.
            float symmetry=.059f*(1-.97f*fade(n->weight*1.6f));
            float prior=symmetry*h[y][RELIEF_W-1-x];
            float d=(nearSum+prior+k*n->target)/(4.037f+symmetry+strength);
            h[y][x]=clamp(d,-2.4f,2.4f);
        }
    }
    // Smooth the final normals with a compact kernel. Use a separate
    // scratch value to retain the measurements for residual checks.
    for(int pass=0;pass<6;pass++){
        for(int j=1;j<RELIEF_H-1;j++)for(int i=1;i<RELIEF_W-1;i++)
            w->grid[j][i].trust=.28f*h[j][i]+.18f*(h[j][i-1]+h[j][i+1]+h[j-1][i]+h[j+1][i]);
        for(int j=1;j<RELIEF_H-1;j++)for(int i=1;i<RELIEF_W-1;i++)
            h[j][i]=w->grid[j][i].trust;
    }
}
void fitRelief(FaceSurface *s,const Makeup *m,HeadGrid row,void *context){
    if(!m->hairGuide)return;
    Work *w=allocate(sizeof *w);
    memset(w,0,sizeof *w);
    projectGrid(w,m,s,row,context);
    if(s->yaw)gather(w,s,m,1);
    if(s->rows[2])gather(w,s,m,2);
    if(s->matched[0]+s->matched[1]>=40)refineDepth(w,s);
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

// Hold out the centre of each cheek. The weaker side has half the
// depth response and the opposite displacement. Inject wrong matches
// next to the holes and a band that cannot physically move at all.
static BOOL inverseTest(void){
    Work *w=allocate(sizeof *w);
    FaceSurface *s=allocate(sizeof *s);
    memset(w,0,sizeof *w);
    memset(s,0,sizeof *s);
    int y=RELIEF_EYE+19,left=RELIEF_HALF-23,right=RELIEF_HALF+23;
    for(int j=-10;j<=10;j++)for(int i=-10;i<=10;i++){
        Node *row=w->grid[y+j];
        row[left+i].response=1;row[right+i].response=.5f;
        if(i||j){
            float bad=(i==1&&j==0)?-4.f:1.f;
            fuse(row+left+i,bad,.85f);
            fuse(row+right+i,-.5f*bad,.85f);
        }
        if(i>=-2&&i<=2)fuse(row+RELIEF_HALF+i,4,1);
    }
    refineDepth(w,s);
    float a=s->relief[y][left],b=s->relief[y][right],centre=s->relief[y][RELIEF_HALF];
    Node *row=w->grid[0];
    for(int i=0;i<RELIEF_W;i++)row[i].uv[1].u=(float)(166-i);
    row[60].uv[1].u+=12;
    visibleRow(row,1);
    BOOL ok=a>.65f&&a<1.1f&&b<-.44f&&b>-1.1f&&mag(centre)<.02f&&
        !row[60].hidden&&row[52].hidden==(1<<1)&&!row[47].hidden;
    WCHAR line[128];
    wsprintfW(line,L"Inverse depth: missing patches %d/%d um, fixed band %d um\r\n",
        (int)(1000*a),(int)(1000*b),(int)(1000*centre));
    logLine(line);
    release(s);release(w);
    return ok;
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
    static float rows[10*PHOTO_SIDE];
    Patch p={0};
    for(int j=0;j<PATCH;j++){
        int x=j%5,y=j/5;
        p.at[j]=(y+2)*PHOTO_SIDE+20+x;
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
        Vote votes[RELIEF_H]={0};
        for(int i=0;i<COUNT(rows);i++)rows[i]=120;
        for(int i=0;i<PATCH;i++)rows[p.at[i]+sign*(PHOTO_SIDE+1)]=120+1.4f*p.front[i];
        for(int j=0;j<16;j++)verticalVote(votes+RELIEF_EYE,&p,rows,.5f);
        if(sign*rowOffset(votes,RELIEF_EYE)<.6f||rowOffset(votes,RELIEF_EYE+22)!=0)return FALSE;
        votes[RELIEF_EYE].sum=0;
        if(rowOffset(votes,RELIEF_EYE)!=0)return FALSE;
    }
    // A sub-millimetre feature shift under a different exposure. Use
    // independent neighbours so the simulated bilinear optimum is known.
    for(int i=0;i<COUNT(rows);i++)rows[i]=112;
    for(int i=0;i<PATCH;i++){
        int at=p.at[i]=3*PHOTO_SIDE+10+9*i;
        float noise=(float)((i*47)%31)-14;
        for(int dx=-3;dx<=3;dx++)rows[at+dx]=112+p.front[i]+(dx-.25f)*noise;
    }
    float d=0;
    if(!measure(&p,rows,.5f,&d)||mag(d-.5f)>.11f)return FALSE;
    memset(rows,0,sizeof rows);
    return !measure(&p,rows,.5f,&d)&&inverseTest();
}
