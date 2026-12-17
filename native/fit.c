#include "fit.h"

// Coordinates in the guides always face screen right. Flipping a reference
// changes the sampling direction only. The source file is never modified.
static const WCHAR *const labels[VIEW_TOTAL][GUIDE_MAX]={
    {L"左瞳孔",L"右瞳孔",L"左颧骨",L"右颧骨",L"左下颌",L"右下颌",L"鼻尖",L"左鼻翼",
     L"右鼻翼",L"左嘴角",L"右嘴角",L"下巴底",L"左眉中",L"上唇顶",L"下唇底",L"左上睑"},
    {L"近眼瞳孔",L"远眼瞳孔",L"鼻尖",L"远侧颧骨"},
    {L"鼻根",L"鼻尖",L"上唇前缘",L"下巴前缘",L"下巴底"}
};
int guideCount(int view){return view==FRONT_REF?16:view==OBLIQUE_REF?4:5;}
const WCHAR *guideName(int view,int which){return labels[view][which];}
U64 referenceId(const Project *p,int i,int view){
    return view==FRONT_REF?p->profiles[i].photo:view==OBLIQUE_REF?p->faces[i].oblique:p->faces[i].side;
}
static BOOL between(int n,int a,int b){return n>=a&&n<=b;}
static int absolute(int n){return n<0?-n:n;}
BOOL guidesPlausible(const Guides *g,int view){
    const Mark *m=g->point;
    for(int i=0;i<guideCount(view);i++)
        if((U32)m[i].x>=PHOTO_SIDE||(U32)m[i].y>=PHOTO_SIDE)return FALSE;
    if(view==SIDE_REF)
        return between(m[1].x-m[0].x,3,35)&&between(m[1].y-m[0].y,10,57)&&
            between(m[2].y-m[1].y,6,40)&&between(m[3].y-m[2].y,5,38)&&
            between(m[4].y-m[3].y,1,29)&&between(m[4].y-m[0].y,40,115)&&
            between(m[1].x-m[2].x,-2,29)&&between(m[2].x-m[3].x,-14,26);
    int dy=absolute(m[0].y-m[1].y),eye=(m[0].y+m[1].y)/2,span=m[1].x-m[0].x;
    if(dy>12)return FALSE;
    if(view==OBLIQUE_REF)return between(span,16,60)&&between(m[2].y-eye,9,50)&&
        between(m[2].x-m[0].x,6,span+24)&&between(m[3].x-m[1].x,-3,32)&&between(m[3].y-eye,3,45);
    int lip=(m[9].y+m[10].y)/2,cheeks=m[3].x-m[2].x;
    return between(span,23,76)&&between(cheeks,52,158)&&span<cheeks&&
        between(m[5].x-m[4].x,35,cheeks+8)&&between(m[11].y-eye,42,129)&&
        between(m[6].y-eye,12,65)&&between(lip-m[6].y,6,43)&&between(m[11].y-lip,10,46)&&
        between(m[8].x-m[7].x,9,51)&&between(m[10].x-m[9].x,15,72)&&
        between(m[14].y-m[13].y,3,26)&&between(m[0].y-m[12].y,4,35)&&between(m[0].y-m[15].y,1,11);
}
static BOOL dimension(int mm,int lo,int hi){return !mm||between(mm,lo,hi);}
BOOL validFaceSet(const Project *p,int i){
    const FaceSet *set=&p->faces[i];
    const Features *f=&set->features;
    if(!dimension(f->eyeZ,102,120)||!dimension(f->lid,6,12)||!dimension(f->brow,11,22)||
       !dimension(f->noseZ,63,84)||!dimension(f->wing,12,21)||!dimension(f->lipZ,34,50)||
       !dimension(f->mouth,19,31)||!dimension(f->lip,7,17)||!between(f->chinOffset,-8,8)||
       !between(f->cheekOffset,-4,4))return FALSE;
    for(int view=0;view<VIEW_TOTAL;view++){
        U64 id=referenceId(p,i,view);
        const Guides *g=&set->guides[view];
        if((U32)g->enabled>1||(U32)g->mirror>1)return FALSE;
        if(id&&(p->obj[i].type!=ACTOR||!getPhoto(id)))return FALSE;
        if(g->enabled&&(!id||!guidesPlausible(g,view)))return FALSE;
        for(int k=0;k<guideCount(view);k++)
            if((U32)g->point[k].x>=PHOTO_SIDE||(U32)g->point[k].y>=PHOTO_SIDE)return FALSE;
    }
    return TRUE;
}
typedef struct {const U32 *img;int flip;} Input;
static U32 pixel(Input a,int x,int y){
    return a.img[limit(y,0,255)*256+limit(a.flip?255-x:x,0,255)];
}
static int lum(U32 q){return (int)(((q>>16)*3+((q>>8)&255)*6+(q&255))/10);}
static U32 patch(Input a,int x,int y,int w){
    U32 r=0,g=0,b=0,n=(2*w+1)*(2*w+1);
    for(int j=y-w;j<=y+w;j++)for(int i=x-w;i<=x+w;i++){
        U32 q=pixel(a,i,j);r+=q>>16;g+=(q>>8)&255;b+=q&255;
    }
    return ((r/n)<<16)|((g/n)<<8)|b/n;
}
static int delta(U32 a,U32 b){
    return absolute((int)(a>>16)-(int)(b>>16))+absolute((int)((a>>8)&255)-(int)((b>>8)&255))+
        absolute((int)(a&255)-(int)(b&255));
}
// Locate paired compact dark features, favouring contrast to the skin above
// and below. A large region of hair or shadow should not win the search.
static int eyeFeature(Input a,int middle,Mark *out){
    int best=-1000;
    for(int y=86;y<=111;y++)for(int x=middle-12;x<=middle+12;x++){
        int l=lum(patch(a,x,y,1));
        int score=lum(patch(a,x,y-5,1))+lum(patch(a,x,y+6,1))-2*l;
        score+=minI(lum(pixel(a,x-5,y)),lum(pixel(a,x+5,y)))-l;
        score-=2*absolute(middle-x)+2*absolute(96-y);
        if(score>best){best=score;*out=(Mark){x,y};}
    }
    return best;
}
static int boundary(Input a,int start,int y,int step,U32 skin){
    U32 back=patch(a,step<0?9:246,y,3);
    int contrast=delta(skin,back);
    int run=0;
    for(int x=start;x>3&&x<252;x+=step){
        U32 c=patch(a,x,y,1);
        // On an uncovered jaw, grey studio paper can have almost the
        // same luminance as the cheek. Detect a return to its colour.
        if(delta(c,skin)>175||(contrast>=45&&delta(c,back)*3<contrast))run++;
        else run=0;
        if(run==4)return x-3*step;
    }
    return start;
}
static int darkLine(Input a,int x,int first,int last,int radius){
    int best=100000,y=first;
    for(int j=first;j<=last;j++){
        int total=0;
        for(int i=x-radius;i<=x+radius;i++)total+=lum(pixel(a,i,j));
        if(total<best){best=total;y=j;}
    }
    return y;
}
static BOOL frontal(Input a,Mark *m){
    if(eyeFeature(a,110,m)<48||eyeFeature(a,146,m+1)<48||
        absolute(m[0].y-m[1].y)>5||!between(m[1].x-m[0].x,27,56))return FALSE;
    int cx=(m[0].x+m[1].x)/2,y=(m[0].y+m[1].y)/2,d=m[1].x-m[0].x;
    int cy=y+6*d/10,jy=y+13*d/10;
    U32 left=patch(a,cx-d/2,cy,4),right=patch(a,cx+d/2,cy,4);
    if(delta(left,right)>159||delta(left,patch(a,12,cy,3))<40)return FALSE;
    for(int k=0;k<2;k++){
        int dir=k?1:-1;
        U32 skin=k?right:left;
        m[2+k]=(Mark){boundary(a,cx+dir*d/2,cy,dir,skin),cy};
        m[4+k]=(Mark){boundary(a,cx+dir*d/2,jy,dir,skin),jy};
    }
    int lip=darkLine(a,cx,y+d,y+14*d/10,6);
    int nose=darkLine(a,cx,y+d*6/10,lip-8,8);
    m[6]=(Mark){cx,nose-maxI(3,d/7)};
    for(int k=0;k<2;k++){
        int dir=k?1:-1;
        int wing=d/4,corner=d*2/5;
        for(int x=wing;x<=d/3;x++)
            if(lum(pixel(a,cx+x*dir,nose))<lum(pixel(a,cx+wing*dir,nose)))wing=x;
        for(int x=d/3;x<=d/2;x++)
            if(lum(patch(a,cx+x*dir,lip,1))<lum(patch(a,cx+corner*dir,lip,1)))corner=x;
        m[7+k]=(Mark){cx+dir*wing,nose};m[9+k]=(Mark){cx+dir*(corner+2),lip};
    }
    int chin=lip+d*2/3,slope=0;
    for(int j=lip+d/2;j<=lip+d*8/10;j++){
        int fall=lum(patch(a,cx,j-2,2))-lum(patch(a,cx,j+2,2));
        if(fall>slope){slope=fall;chin=j;}
    }
    m[11]=(Mark){cx,chin};
    m[12]=(Mark){m[0].x,darkLine(a,m[0].x,m[0].y-d/2,m[0].y-d/5,4)};
    int top=lip-3,bottom=lip+3;
    for(int j=-d/5;j<=d/5;j++){
        U32 q=patch(a,cx,lip+j,1);
        if((int)(q&255)-(int)((q>>8)&255)>-8){
            top=minI(top,lip+j);bottom=maxI(bottom,lip+j);
        }
    }
    m[13]=(Mark){cx,top};m[14]=(Mark){cx,bottom};
    m[15]=(Mark){m[0].x,m[0].y-maxI(3,d/11)};
    return between(m[3].x-m[2].x,63,144)&&between(m[5].x-m[4].x,44,138);
}
// Follow the continuous silhouette from the background, rejecting a busy
// or poorly separated background rather than guessing facial depth.
static int edge(Input a,int y){
    U32 back=patch(a,244,y,3);
    int n=0;
    for(int x=235;x>125;x--){
        U32 q=pixel(a,x,y);
        int chroma=absolute(((int)(q>>16)-(int)(q&255))-((int)(back>>16)-(int)(back&255)));
        if(delta(q,back)>39||chroma>14)n++;
        else n=0;
        if(n==4)return x+3;
    }
    return -1;
}
// A partial boundary texel represents the area of foreground it covers.
// Estimate that fraction using a pair of samples on either side. Use the
// small immutable image even in close-ups so moving the camera or evicting
// a full-size texture cannot move a vertex.
static float coverage(Input a,int x,int y){
    U32 back=patch(a,x+5,y,1);
    int contrast=delta(pixel(a,x-2,y),back);
    float X=(float)x;
    if(contrast<40)return X+.5f;
    for(int i=0;i<=1;i++)
        X+=clamp((delta(pixel(a,x+i,y),back)-6.f)/(contrast-6),0,1);
    return X;
}
BOOL traceProfile(const U32 *img,const Guides *g,ProfileTrace *out){
    memset(out,0,sizeof *out);
    if(!img||!g->enabled||!guidesPlausible(g,SIDE_REF))return FALSE;
    const Mark *m=g->point;
    Input a={img,g->mirror};
    int begin=m[0].y,d=m[4].y-begin,tip=m[1].y-begin,lip=m[2].y-begin;
    if(!between(tip*100/d,20,44)||!between(lip*100/d,43,68))return FALSE;
    float raw[116];
    int offset[4]={0},jagged=0;
    for(int j=0;j<=d;j++){
        int y=begin+j,x=edge(a,y);
        // The line turns almost horizontal at the bottom of the chin.
        // Ignore the neck and use a short return to the underside.
        if(j>=d-1&&(x<0||x<raw[j-1]-5)){
            raw[j]=raw[j-1]-3;continue;
        }
        if(x<0||x>233||!between(x-m[0].x,-d/4,d/3))return FALSE;
        for(int k=0;k<4;k++)if(y==m[k].y){
            offset[k]=m[k].x-x;
            if(absolute(offset[k])>6)return FALSE;
        }
        raw[j]=coverage(a,x,y);
        if(j&&j<d-2){
            float diff=raw[j]-raw[j-1];
            if(diff>4||diff< -8)return FALSE;
            if(diff>2||diff< -3)jagged++;
        }
    }
    if(jagged>d/10||raw[tip]-raw[0]<.065f*d)return FALSE;
    // Smooth an isolated noisy row without flattening the lip cleft. A
    // dragged pin changes a neighbourhood, leaving other anchors intact.
    for(int j=0;j<=d;j++){
        float x=(raw[maxI(j-1,0)]+2*raw[j]+raw[minI(j+1,d)])*.25f;
        out->observed[j]=x;
        for(int k=0;k<4;k++){
            float t=clamp(1-absolute(begin+j-m[k].y)/(d*(k==2?.09f:.16f)),0,1);
            x+=offset[k]*t*t*(3-2*t);
        }
        out->edge[j]=x;
    }
    int peak=tip;
    for(int j=tip-3;j<=tip+3;j++)if(out->edge[j]>out->edge[peak])peak=j;
    // The first indentation below the upper vermilion is the lip seam.
    // Bound the search so a weak seam cannot snap to the chin crease.
    int seam=lip+d/16;
    for(int j=lip+2;j<=minI(lip+d/9,68*d/100);j++)
        if(out->edge[j]<out->edge[seam])seam=j;
    out->tip=(peak*.75f+tip*.25f)/d;
    out->seam=clamp((float)seam/d,.54f,.68f);
    out->rows=d;
    return TRUE;
}
// Compare measured image edges (before pin edits) with actual rendered
// pixels in a single-actor side view. Return tenths of a pixel.
int profileError(const Surface *s,const ProfileTrace *trace,Mark *projected){
    Vec a=sub(s->profileRoot,s->eye),b=sub(s->profileBase,s->eye);
    if(!trace->rows||dot(a,s->forward)<.075f||dot(b,s->forward)<.075f)return -1;
    float scale=s->focal/dot(a,s->forward);
    float height=dot(a,s->up)*scale-dot(b,s->up)*s->focal/dot(b,s->forward);
    float top=s->h*.5f-dot(a,s->up)*scale;
    float anchor=s->w*.5f+dot(a,s->right)*scale;
    if(height<20||top<0||top+height>=s->h)return -1;
    float error=0;
    int n=0;
    for(int j=0;j<=trace->rows;j++){
        int y=(int)(top+height*j/trace->rows);
        float x=anchor+(trace->observed[j]-trace->observed[0])*height/trace->rows;
        if(projected)projected[j]=(Mark){(int)x,y};
        if(j*100>96*trace->rows)continue;
        int end=s->w;
        while(end>0&&!s->ids[y*s->w+end-1])end--;
        if(!end)return -1;
        error+=end>x?end-x:x-end;
        n++;
    }
    return (int)(10*error/n+.5f);
}
static BOOL profile(Input a,Mark *m){
    int x[181];
    for(int i=70;i<=180;i++)x[i]=edge(a,i);
    int tip=108,bridge=89;
    for(int j=94;j<130;j++)if(x[j]>x[tip])tip=j;
    if(!between(x[tip],150,232))return FALSE;
    for(int j=80;j<tip-9;j++)if(x[j]<=x[bridge]&&x[j]>=x[tip]-24)bridge=j;
    int first=bridge;
    while(first>80&&x[first-1]==x[bridge])first--;
    bridge=(bridge+first+1)/2;
    int lip=tip+11;
    for(int j=tip+9;j<=tip+25;j++)if(x[j]>x[lip])lip=j;
    int chin=lip+19;
    for(int j=lip+16;j<=minI(lip+23,175);j++)if(x[j]>x[chin])chin=j;
    int low=chin+1;
    while(low<180&&x[low]>x[chin]-9)low++;
    if(low>=180||x[low]<0)return FALSE;
    m[0]=(Mark){x[bridge],bridge};m[1]=(Mark){x[tip],tip};
    m[2]=(Mark){x[lip],lip};m[3]=(Mark){x[chin],chin};m[4]=(Mark){x[low-1]-2,low};
    return x[tip]-x[bridge]>=5;
}
static BOOL oblique(Input a,Mark *m){
    if(eyeFeature(a,144,m)<44||eyeFeature(a,173,m+1)<44||absolute(m[0].y-m[1].y)>6)return FALSE;
    int y=(m[0].y+m[1].y)/2,x=(m[0].x+m[1].x)/2;
    int under=darkLine(a,x+3,y+18,y+34,4);
    int best=-1;
    for(int j=under-8;j<=under-3;j++)for(int i=x+3;i<x+15;i++){
        int level=lum(patch(a,i,j,1));
        if(level>best){best=level;m[2]=(Mark){i,j};}
    }
    m[3]=(Mark){edge(a,y+14),y+14};
    return between(m[3].x-m[1].x,1,23);
}

BOOL estimateGuides(const U32 *img,int view,Guides *g){
    static const Mark defaults[VIEW_TOTAL][GUIDE_MAX]={
        {{110,96},{146,96},{87,113},{169,113},{94,143},{162,143},{128,120},{118,123},
         {138,123},{113,139},{143,139},{128,165},{110,84},{128,134},{128,145},{110,93}},
        {{143,95},{171,95},{168,116},{181,109}},
        {{181,88},{194,112},{188,129},{183,147},{174,157}}
    };
    int flip=g->mirror;
    memset(g,0,sizeof *g);g->mirror=flip;
    Input a={img,flip};
    BOOL ok=img&&(view==FRONT_REF?frontal(a,g->point):view==OBLIQUE_REF?oblique(a,g->point):profile(a,g->point));
    if(!ok||!guidesPlausible(g,view)){
        memcpy(g->point,defaults[view],sizeof g->point);
        return FALSE;
    }
    g->enabled=TRUE;
    return TRUE;
}
static void tones(Project *p,int i,const Mark *m,Input a){
    Shape *s=&p->profiles[i].shape;
    int x=(m[0].x+m[1].x)/2,y=(m[0].y+m[1].y)/2;
    int length=m[11].y-y,span=m[1].x-m[0].x;
    U32 left=patch(a,m[0].x,y+length/4,4),right=patch(a,m[1].x,y+length/4,4);
    U32 skin=mixColor(left,right,128),hair=patch(a,x,y-length*4/5,4),back=patch(a,16,40,4);
    if(delta(left,right)<165&&delta(skin,back)>45)s->skin=mixColor(skin,0xffead9,16);
    if(delta(hair,back)>48)s->hair=hair?hair:1;
    int dx=span*8/5,cy=minI(241,m[11].y+length);
    U32 coat=mixColor(patch(a,x-dx,cy,5),patch(a,x+dx,cy,5),128);
    if(delta(coat,back)>32)p->obj[i].color=coat;
}
static int measure(int pixels,int scale,int base){return (pixels*scale+base/2)/base;}
BOOL applyGuides(Project *p,int i,int view){
    FaceSet *set=&p->faces[i];Profile *a=&p->profiles[i];
    const Guides *g=&set->guides[view];
    if(!g->enabled||!guidesPlausible(g,view)||!referenceId(p,i,view))return FALSE;
    const Mark *m=g->point;
    Features *f=&set->features;
    Shape *s=&a->shape;
    if(view==FRONT_REF&&!(a->locks&LOCK_COLORS)){
        Input input={getPhoto(a->photo),g->mirror};
        if(!input.img)return FALSE;
        tones(p,i,m,input);
    }
    if(a->locks&LOCK_SHAPE)return view==FRONT_REF&&!(a->locks&LOCK_COLORS);
    if(view==FRONT_REF){
        int eye=(m[0].y+m[1].y)/2,chin=m[11].y,base=chin-eye;
        int cheek=m[3].x-m[2].x,span=m[1].x-m[0].x;
        // A face roughly spans 1.2 times the vertical pupil-to-chin distance.
        // Divide out global horizontal scaling before fitting smaller features.
        int faceWidth=minI(cheek,(m[5].x-m[4].x)*5/4);
        s->face=limit(measure(faceWidth,81,base),85,115);
        s->eyes=limit(measure(span,218,cheek),90,110);
        // Use the jaw relative to facial height too. An exposed ear can
        // widen the cheek estimate and otherwise narrow a square chin.
        int jaw=m[5].x-m[4].x;
        s->jaw=limit((measure(jaw,124,cheek)+3*measure(jaw,98,base)+2)/4,85,115);
        f->eyeZ=limit(111+(base*10-span*19)/14,102,120);
        f->lid=limit(measure(m[0].y-m[15].y,220,base),6,12);
        f->brow=limit(measure(m[0].y-m[12].y,113,base),11,22);
        f->noseZ=limit(measure(chin-m[6].y,f->eyeZ,base),63,84);
        f->wing=limit(measure(m[8].x-m[7].x,74,cheek),12,21);
        f->lipZ=limit(measure(chin-(m[9].y+m[10].y)/2,f->eyeZ,base),34,50);
        f->mouth=limit(measure(m[10].x-m[9].x,69,cheek),19,31);
        f->lip=limit(measure(m[14].y-m[13].y,99,base),7,17);
    }else if(view==OBLIQUE_REF){
        // Perspective at an approximate 45 degrees. Keep this a small
        // correction, since the precise focal length and yaw are unknown.
        int span=m[1].x-m[0].x;
        int breadth=measure(m[3].x-m[1].x,30,span);
        int depth=measure(2*m[2].x-m[0].x-m[1].x,15,span);
        f->cheekOffset=limit((breadth-6)+(depth-8)/2,-4,4);
    }else{
        int base=m[4].y-m[0].y;
        int out=measure(m[1].x-m[0].x,110,base);
        s->nose=limit(100+3*(out-18),80,120);
        f->chinOffset=limit(6+(m[3].x-m[2].x)*108/base,-8,8);
    }
    return TRUE;
}
BOOL assignReference(Project *p,int i,int view,U64 id){
    if(!id||!getPhoto(id))return FALSE;
    FaceSet *set=&p->faces[i];
    U64 *entry=view==FRONT_REF?&p->profiles[i].photo:view==OBLIQUE_REF?&set->oblique:&set->side;
    Guides *g=&set->guides[view];
    if(id!=*entry){
        *entry=id;memset(g,0,sizeof *g);
    }
    if(!g->enabled&&!estimateGuides(getPhoto(id),view,g))return FALSE;
    return applyGuides(p,i,view);
}
BOOL fitPhoto(Project *p,int i){return assignReference(p,i,FRONT_REF,p->profiles[i].photo);}
U64 readReference(const WCHAR *path){
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(file==INVALID_HANDLE_VALUE)return 0;
    LARGE_INTEGER n;
    U64 id=0;
    if(GetFileSizeEx(file,&n)&&n.QuadPart>=57&&n.QuadPart<=IMAGE_BYTES){
        U8 *png=allocate(n.LowPart);
        U32 *sample=allocate(PHOTO_PIXELS*4);
        if(readAll(file,png,n.LowPart)&&decodePortrait(png,(int)n.LowPart,sample))
            id=keepPhoto(sample,png,(int)n.LowPart);
        release(png);release(sample);
    }
    CloseHandle(file);return id;
}
BOOL exportReference(const WCHAR *path,U64 id){
    int bytes;
    const U8 *source=getOriginal(id,&bytes);
    if(!source)return FALSE;
    HANDLE file=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
    if(file==INVALID_HANDLE_VALUE)return FALSE;
    BOOL ok=writeAll(file,source,bytes)&&FlushFileBuffers(file);
    CloseHandle(file);
    if(!ok)DeleteFileW(path);
    return ok;
}
void pictureCamera(Camera *c,int cm,int direction,BOOL fullBody){
    float height=cm*.01f;
    c->yaw=180;c->pitch=0;c->fov=fullBody?36.f:22.8f;
    c->eye=vec(0,fullBody?3.58f:1.05f,height*(fullBody?.5f:.905f));
    if(!fullBody)c->eye.x=-.009f*cosine(direction*DEG)-.032f*sine(direction*DEG);
}
