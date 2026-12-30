#include "bodyfit.h"
#include "solid.h"
#include "cloth.h"

// One indexed envelope. The bottom circle splits along a shared perineal
// seam, the armholes are boundaries of the rib cage, and each limb uses
// the same ring on both sides of its hinge. The high-detail face, fingers
// and footwear fit over closed, recessed ends of this mesh.
enum { RING=32, LIMB=24, PIT=14, TOP=PIT+4, SHELL_NODES=4608, FACES=2*SHELL_NODES };
enum { COAT,CUFF,TROUSER,COLLAR,SKIN_TONE,SOLE,NECK_SKIN,COLOURS };
typedef struct {int a,b,c,cloth;} Patch;
typedef struct {
    Vec cut,sheet,drift,rate,shear;
    float ease,fold,indent;
    Vec rest;
    int panel,upstream;
    float strain,occlusion,speed2;
} Garment;
static void panelMotion(Garment *g,const Drape *a,const Drape *b,float t){
    g->drift=mixV(a->drift,b->drift,t);
    g->rate=mixV(a->rate,b->rate,t);
}
typedef struct {
    Vec p[SHELL_NODES],normal[SHELL_NODES];
    Binding binding[SHELL_NODES];
    Garment cloth[SHELL_NODES];
    Vertex vertex[SHELL_NODES];
    Patch face[FACES];
    int nodes,faces,torso[32][RING],bridge[9];
} Envelope;
typedef struct {float along,x,y;} Cut;
static const Cut chest[]={
    {.905f,.157f,.107f},{.935f,.17f,.12f},{.943f,.18f,.131f},{.951f,.181f,.132f},
    {.975f,.172f,.127f},{1.005f,.164f,.118f},{1.048f,.154f,.11f},{1.078f,.150f,.107f},
    {1.095f,.15f,.105f},{1.117f,.152f,.108f},{1.163f,.154f,.109f},{1.19f,.157f,.113f},
    {1.225f,.164f,.115f},{1.256f,.169f,.117f},{1.283f,.179f,.119f},
    {1.32f,.183f,.121f},{1.37f,.193f,.115f},{1.412f,.198f,.104f},{1.453f,.168f,.087f},
    {1.471f,.126f,.078f},{1.483f,.083f,.069f},{1.488f,.071f,.065f},
    {1.507f,.064f,.063f},{1.516f,.061f,.061f},{1.517f,.049f,.051f},
    {1.531f,.046f,.050f},{1.548f,.043f,.049f},{1.565f,.043f,.05f},
    {1.6f,.046f,.048f},{1.64f,.054f,.058f},
    {1.686f,.063f,.062f},{1.726f,.051f,.049f}
};
static int point(Envelope *e,Vec p,Binding b){
    if(e->nodes>=SHELL_NODES)ExitProcess(ERROR_BUFFER_OVERFLOW);
    int i=e->nodes++;e->p[i]=p;e->normal[i]=vec(0,0,0);
    e->binding[i]=b;
    e->cloth[i]=(Garment){.cut=p};
    return i;
}
static void accumulate(Envelope *e,int a,int b,int c){
    Vec normal=cross(sub(e->p[b],e->p[a]),sub(e->p[c],e->p[a]));
    e->normal[a]=add(e->normal[a],normal);
    e->normal[b]=add(e->normal[b],normal);
    e->normal[c]=add(e->normal[c],normal);
}
static void facetPatch(Envelope *e,int a,int b,int c,int cloth){
    if(e->faces>=FACES)ExitProcess(ERROR_BUFFER_OVERFLOW);
    accumulate(e,a,b,c);
    e->face[e->faces++]=(Patch){a,b,c,cloth};
}
static void strip(Envelope *e,const int *lo,const int *hi,int i,int n,int cloth){
    int j=(i+1)%n;
    facetPatch(e,lo[i],lo[j],hi[i],cloth);
    facetPatch(e,hi[i],lo[j],hi[j],cloth);
}
static void closeTip(Envelope *e,const int *lo,int n,Vec top,int cloth){
    int tip=point(e,top,e->binding[lo[0]]);
    for(int i=0;i<n;i++)facetPatch(e,lo[i],lo[(i+1)%n],tip,cloth);
}
static Vec mid(const Vec *p){return mixV(p[0],p[1],.5f);}
// Reduced scapulothoracic glide in rib-cage coordinates. The posterior
// ridge moves around the ribs as the humerus rises. The collar follows
// the medial end of the clavicle much less than the sleeve cap does.
typedef struct {float elevation,reach,brace,load,socket,lift;Vec trap;} Girdle;
static Girdle girdle(const DropSample *f,int k,float w,float h){
    Vec arm=unit(sub(f->pos[D_ELBOW+k],f->pos[D_SHOULDER+k]));
    Vec a=projectAxes(&f->torso,arm);
    Vec offset=projectAxes(&f->torso,sub(f->pos[D_SHOULDER+k],mid(f->pos)));
    float lift=clamp(offset.z-.433f*h,-.046f,.046f);
    float pressure=f->pad[D_HAND+k].force+f->pad[D_ELBOW+k].force+f->pad[D_WRIST+k].force;
    float brace=pressure/(pressure+130);
    const TensilePath *p=f->field.bank[k].path;
    float liftArm=clamp((a.z+.95f)*.62f,0,1);
    float pull=clamp(.54f*a.y+.26f*f->reach[k]+offset.y*6,-.55f,1);
    float effort=clamp(.40f*p[LONG_TRICEPS].belly+.34f*p[LONG_BICEPS].belly+
        .4f*liftArm+.34f*brace+.20f*f->guard,0,1);
    return (Girdle){liftArm,pull,brace,effort,clamp((k?1:-1)*offset.x-.174f*w,-.04f,.04f),lift,
        f->field.side[k][SOFT_TRAP].skin.pull};
}
static float ridge(float t){float d=1+t*t;return 1/(d*d);}
static Vec ribCage(const Girdle *g,float x,float back,float level,float w,float h){
    float side=x<0?-1.f:1.f,u=side*x;
    float cap=ridge((level-1.410f)/.093f)*u*u;
    float front=clamp(back,0,1),rear=clamp(-back,0,1);
    float blade=ridge((u-.54f-.21f*g->reach)/.27f)*
        ridge((level-1.352f-.052f*g->elevation+.077f*(1-u))/.102f);
    float clavicle=ridge((level-1.400f-.031f*u-.021f*g->elevation*u)/.021f);
    // The anterior fold runs from the sternum towards the moving
    // insertion on the humerus. Shift its high point as the arm lifts.
    float pec=ridge((level-1.324f-(.036f+.050f*g->elevation)*u)/.083f)*
        ridge((u-.47f+.11f*g->reach)/.48f);
    float insert=ridge((u-.70f)/.24f)*ridge((level-1.334f-.057f*g->elevation)/.059f);
    float slope=ridge((level-1.475f+.025f*u)/.04f)*u;
    Vec tissue=mul(g->trap,slope*(.85f-.38f*front));
    tissue.z=clamp(tissue.z,-.006f,.006f);
    return add(tissue,vec(side*cap*(.70f*g->socket+w*(.005f*g->load-.006f*g->reach)),
        w*(.023f*g->reach*cap+front*(pec*(.006f+.008f*g->load)+clavicle*.004f+
            insert*(.006f+.006f*g->brace))-
            rear*(.005f+.009f*g->load)*blade),
        cap*(g->lift*.84f+h*(.017f*g->elevation-.005f*g->brace))-
            h*slope*(.018f-.011f*g->elevation)+h*front*clavicle*.001f));
}
static void trunk(Envelope *e,const DropMap *map,float breath,const Expression *cues,const Shape *shape){
    const DropSample *f=map->sample;
    const Axes *a=&f->torso;
    float w=map->scene.width,h=map->scene.height;
    Vec hip=mid(f->pos),head=f->pos[D_HEAD];
    Girdle shoulders[]={girdle(f,0,w,h),girdle(f,1,w,h)};
    float turn=dot(f->head.front,a->right);
    float swallow=cues?cues->swallow:0;
    _Static_assert(COUNT(chest)<=COUNT(e->torso),"insufficient chest rings");
    for(int i=0;i<COUNT(chest);i++){
        Cut v=chest[i];
        float spread=cervicalSpread(shape,w,v.along);
        v.x+=spread;v.y+=.22f*spread;
        int *row=e->torso[i];
        float neck=clamp((v.along-1.486f)*7.4f,0,1);
        neck=neck*neck*(3-2*neck);
        for(int j=0;j<RING;j++){
            int at=(j+4)%16;
            if(i>PIT&&i<TOP&&at>0&&at<8)continue;
            float angle=2*PI*j/RING;
            // Two material edges follow the lapel all the way to the neck.
            if(i>=10&&i<=21&&j>=5&&j<=11){
                float open=clamp((v.along-1.19f)/.296f,0,1);
                float span=.021f+.492f*open;
                int d=j<8?8-j:j-8;
                float flap=.152f+.48f*open+(i==17?.055f:i==18?-.042f:0);
                float off=d==3?.575f+.146f*open:d==2?flap:d?span:0;
                angle=PI*.5f+(j<8?-off:off);
            }
            float c=cosine(angle),s=sine(angle);
            float side=c<0?-1.f:1.f;
            Vec offset=vec(v.x*w*c,v.y*w*s,(v.along-.961f)*h);
            if(i>=10&&i<=22)offset=add(offset,ribCage(&shoulders[side>0],c,s,v.along,w,h));
            float crease=0;
            if(i<20){
                float t=clamp((v.along-.944f)*1.94f,0,1);
                Vec shift=fibreOffset(&f->field.side[side>0][SOFT_COAT].skin,t,c,s,.144f*w);
                crease=.0032f*sine(71*v.along+3*s+side*c)*4*t*(1-t);
                offset=add(offset,mul(shift,.66f));
                offset.y+=clamp(s,0,1)*.004f*breath*4*t*(1-t);
                if(j==8&&i<12)offset.y+=.002f;
                if((j==7||j==9)&&i>=11)offset.y+=.008f;
                if((j==6||j==10)&&i>=11)offset.y+=.003f;
                if(j==8&&i>=12)offset.y-=.004f;
            }
            if(i>=PIT&&i<=TOP&&at<=8){
                // A continuous oval rim avoids the old 18 mm lateral
                // step at the corners of the rectangular ring cutout.
                float rim=clamp(2*c*c-1,0,1);
                float under=clamp((1.39f-v.along)*9,0,1);
                offset.x+=side*w*((.015f-.023f*under)*rim-.004f);
                if(i==PIT)offset.z+=.019f*(1-c*c);
                if(i==TOP)offset.z+=.009f*c*c;
            }
            Vec p=add(hip,rotateAxes(a,offset));
            // Match the shoulder sockets as the relaxed chest lifts and
            // the hips shift over planted feet after a moving recovery.
            if(i<=21){
                Vec delta=sub(mid(f->pos+D_SHOULDER),add(hip,mul(a->up,.433f*h)));
                delta=sub(delta,mul(a->up,dot(delta,a->up)));
                p=add(p,mul(delta,clamp((v.along-.961f)/.433f,0,1)));
            }
            // Follow the head independently, keeping the lower collar on
            // the chest even when the face turns away from the ground.
            if(neck){
                Vec vHead=vec(v.x*w*c,v.y*w*s-.006f,(v.along-1.666f)*h);
                p=mixV(p,add(head,rotateAxes(&f->head,vHead)),neck);
                if(i>=24){
                    float t=clamp((v.along-1.517f)/.086f,0,1),visible=4*t*(1-t);
                    float band=ridge((c-side*(.29f+.58f*t))/.22f);
                    float tendon=visible*band*clamp(1-side*turn*.68f+.26f*f->guard,.5f,2);
                    float larynx=ridge(c/.34f)*ridge((v.along-1.55f-.011f*swallow)/.017f);
                    float out=w*clamp(s*2,0,1)*(.0038f*tendon+(.0038f+.002f*swallow)*larynx);
                    p=add(p,rotateAxes(a,vec(c*out,s*out+.0016f*breath*visible,.003f*larynx*swallow)));
                }else if(i>=21){
                    p=add(p,mul(a->up,.004f*breath-.008f*clamp(s,0,1)+.003f*c*turn));
                }
            }
            float level=clamp(18+(v.along-.905f)*19,18,34.95f);
            float span=level>=29?1.93f:3.92f;
            row[j]=point(e,p,bindSolid(vec(span*c,1.94f*s,level),neck>.5f?f->head:*a));
            if(i<24){
                Garment *g=e->cloth+row[j];
                float levelOnCoat=clamp((v.along-.96f)*2.22f,0,1);
                int k=side>0;
                g->panel=1;
                g->rest=vec(v.x*w*c,v.y*w*s,v.along*h);
                if(i&&!(i>PIT&&i<=TOP&&at<8))g->upstream=e->torso[i-1][j]+1;
                panelMotion(g,f->cloth+D_HIP+k,f->cloth+D_SHOULDER+k,levelOnCoat);
                g->fold=crease;
                g->ease=i<3||i>=20?.0024f:.0051f;
            }else e->cloth[row[j]].rest=vec(c,s,v.along*1000);
        }
        if(i)for(int j=0;j<RING;j++){
            if(i>PIT&&i<=TOP&&(j+4)%16<8)continue;
            int cloth=i<2?TROUSER:i==2?CUFF:i<21?COAT:i<=24?COLLAR:NECK_SKIN;
            if(i>=12&&i<21){
                int d=j<8?7-j:j-8;
                if(!d)cloth=COLLAR;
                else if(d==1)cloth=CUFF;
            }
            strip(e,e->torso[i-1],row,j,RING,cloth);
        }
    }
    closeTip(e,e->torso[COUNT(chest)-1],RING,add(head,mul(f->head.up,.083f*h)),NECK_SKIN);
    e->cloth[e->nodes-1].rest=vec(0,0,1749);
    for(int i=1;i<8;i++){
        float t=(i-4)*.25f;
        e->bridge[i]=point(e,add(hip,rotateAxes(a,vec(0,.104f*w*t,(-.106f+.046f*t*t)*h))),
            bindSolid(vec(0,1.94f*t,18),*a));
        e->cloth[e->bridge[i]].ease=.003f;
    }
}
// Carry a transverse direction by the shortest rotation between the
// segments. This avoids choosing a world-up axis near a vertical limb.
static Vec carry(Vec x,Vec a,Vec b){
    float c=dot(a,b);
    if(c<-.999f)return unit(sub(x,mul(b,dot(x,b))));
    return unit(sub(x,mul(add(a,b),dot(x,b)/(1+c))));
}
static void outlet(const Envelope *e,int *ring,int arm,int k){
    int base=k?0:16;
    for(int i=0;i<LIMB;i++){
        if(arm){
            int row=i<2?2+i:i<10?4:i<14?14-i:i<22?0:i-22;
            int col=i<2?4:i<10?6-i:i<14?-4:i<22?i-18:4;
            ring[i]=e->torso[PIT+row][(base+col+RING)%RING];
        }else if(i>8&&i<16)ring[i]=e->bridge[k?i-8:16-i];
        else ring[i]=e->torso[0][(base+RING+(i<=8?-i:24-i))%RING];
    }
}
static const Cut sleeve[]={
    {.12f,.075f,.068f},{.20f,.077f,.070f},{.28f,.074f,.067f},{.39f,.07f,.062f},
    {.49f,.066f,.058f},{.61f,.061f,.055f},{.74f,.058f,.053f},{.795f,.057f,.052f},{.84f,.056f,.052f},
    {.88f,.055f,.052f},{.915f,.055f,.052f},{.945f,.054f,.051f},{.972f,.053f,.05f},{1,.053f,.05f},
    {1.038f,.052f,.05f},{1.068f,.052f,.05f},{1.096f,.052f,.049f},{1.139f,.053f,.049f},
    {1.18f,.053f,.048f},{1.23f,.053f,.048f},{1.29f,.052f,.048f},{1.41f,.05f,.046f},
    {1.56f,.048f,.044f},{1.68f,.046f,.043f},{1.79f,.045f,.042f},{1.91f,.045f,.043f},
    {1.921f,.046f,.044f},{1.992f,.044f,.042f},{2,.028f,.024f}
};
static const Cut pants[]={
    {.21f,.078f,.092f},{.26f,.08f,.091f},{.31f,.079f,.088f},{.42f,.075f,.08f},
    {.54f,.07f,.076f},{.66f,.065f,.072f},{.75f,.061f,.068f},{.85f,.058f,.064f},
    {.878f,.057f,.063f},{.907f,.056f,.062f},{.946f,.055f,.06f},{.981f,.055f,.058f},{1,.055f,.057f},
    {1.04f,.054f,.055f},{1.068f,.054f,.055f},{1.095f,.054f,.056f},{1.13f,.055f,.059f},
    {1.17f,.057f,.061f},{1.215f,.058f,.063f},{1.27f,.059f,.065f},
    {1.38f,.057f,.064f},{1.48f,.052f,.061f},{1.58f,.05f,.056f},{1.71f,.046f,.051f},
    {1.79f,.045f,.05f},{1.85f,.047f,.052f},{1.91f,.046f,.049f},{1.95f,.048f,.052f},
    {1.977f,.047f,.05f},{1.98f,.033f,.036f},{2,.028f,.031f}
};
// Anatomical landmarks in the instantaneous plane of flexion. A patella
// slides proximally on extension; the olecranon stays on the ulna. Two
// condyles flank the crease. Smooth out the axis as the joint straightens.
static float jointContour(Vec radial,Vec a,Vec b,Vec axis,float t,float bend,int arm){
    float u=t-1,flex=clamp(bend*1.85f,0,1);
    Vec outside=add(sub(a,b),mul(axis,.38f*(1-flex)));
    float front=clamp(dot(radial,unit(outside)),0,1);
    float flank=dot(radial,unit(cross(add(a,b),outside)));
    float centre=arm?.042f:-.066f+.094f*flex;
    float d=(u-centre)*(arm?12.f:9.f);
    float cap=front*front*front/(1+d*d);
    float condyle=flank*flank/(1+145*u*u);
    return (arm?.006f:.009f)*cap+(.0045f+.002f*flex)*condyle;
}
static Binding attachment(int arm,float side,float t,float c,float s,Vec x,Vec y,Vec along){
    if(arm){
        float level=t<=1?4+7*t:11+5.93f*(t-1);
        Axes axes={mul(along,side),mul(x,side),y};
        return bindSolid(vec(side*level,.97f*c*side,27+1.93f*s),axes);
    }
    Axes axes={mul(x,side),mul(y,-side),mul(along,-1)};
    return bindSolid(vec(side*(2.5f+1.44f*c),-side*1.94f*s,18-8.97f*t),axes);
}
// Join the actual armhole to the shaft along each material meridian.
// The medial rim may start more than 100 mm below the shoulder pivot.
// A circular first row there would run back up through the rib cage.
// Add a Hermite correction to the moving sleeve, with zero offset and
// slope at the insertion. Over the acromion the departure direction
// blends from the shoulder slope into the arm's instantaneous axis.
#define CAP_END .61f
static Vec sleeveCap(Vec anchor,Vec p,Vec span,Vec tangent,float s,float u){
    Vec delta=sub(anchor,sub(p,mul(span,u)));
    float crown=clamp((s+.12f)*.92f,0,1);
    crown*=crown*(3-2*crown);
    Vec initial=mixV(mul(delta,-1),sub(tangent,span),crown);
    return add(p,mul(add(mul(delta,1+2*u),mul(initial,u)),(1-u)*(1-u)));
}
static void limb(Envelope *e,const DropMap *map,int arm,int k){
    const DropSample *f=map->sample;
    float w=map->scene.width,side=k?1.f:-1.f;
    int rows[2][LIMB],rim[LIMB];
    outlet(e,rows[0],arm,k);
    memcpy(rim,rows[0],sizeof rim);
    const Cut *path=arm?sleeve:pants;
    int count=arm?COUNT(sleeve):COUNT(pants);
    Vec start=f->pos[(arm?D_SHOULDER:D_HIP)+k],hinge=f->pos[(arm?D_ELBOW:D_KNEE)+k];
    Vec end=f->pos[(arm?D_WRIST:D_ANKLE)+k];
    Vec a=unit(sub(hinge,start)),b=unit(sub(end,hinge));
    Vec axis=arm?mul(f->torso.right,side):mul(f->torso.up,-1);
    Vec x=mul(arm?f->torso.front:f->torso.right,side);
    float bend=clamp(.5f-.5f*dot(a,b),0,1);
    const JointDrive *drive=&f->joint[arm][k];
    float elevate=clamp(.5f+.5f*dot(a,f->torso.up),0,1);
    float abduct=clamp(side*dot(a,f->torso.right),0,1);
    float glide=arm?elevate:abduct;
    Girdle cap=arm?girdle(f,k,w,map->scene.height):(Girdle){0};
    Vec span=mul(sub(hinge,start),CAP_END);
    Vec tangent=add(mul(f->torso.right,side),mul(f->torso.up,.39f*cap.elevation-.31f));
    tangent=mul(unit(add(tangent,mul(a,.24f))),(.161f+.017f*cap.load)*w);
    Vec socket=arm?add(mul(f->torso.up,.022f*glide),mul(f->torso.front,.011f*dot(a,f->torso.front))):
        mul(f->torso.right,.008f*side*glide);
    for(int j=0;j<count;j++){
        Cut cut=path[j];
        float t=cut.along,u=t>1?t-1:t;
        float flex=clamp(.5f+2.24f*(t-1),0,1);
        Vec along=unit(mixV(a,b,flex));
        Vec origin=t<=1?mixV(start,hinge,u):mixV(hinge,end,u);
        // Round the crease with a quadratic transition. Keep the outside
        // of the elbow/knee full while gathering material on the inside.
        Vec fold=mul(sub(b,a),flex*(1-flex));
        origin=add(origin,mul(fold,arm?.032f:.045f));
        float proximal=clamp(1-2.15f*t,0,1);
        // Glide over the thorax/hip without displacing the wrist or foot.
        origin=add(origin,mul(socket,proximal));
        if(!arm)origin=add(origin,mul(a,.008f*bend/(1+89*(t-1)*(t-1))));
        x=carry(x,axis,along);axis=along;
        Vec y=cross(along,x);
        const FibreBand *band=f->field.side[k]+(arm?SOFT_UPPER:SOFT_THIGH)+(t>1);
        int *lo=rows[j&1],*hi=rows[1-(j&1)];
        for(int i=0;i<LIMB;i++){
            float angle=2*PI*i/LIMB,c=cosine(angle),s=sine(angle);
            Vec radial=add(mul(x,c),mul(y,s));
            Vec pole=arm?mul(f->torso.front,-1):f->torso.front;
            float detail=jointContour(radial,a,b,pole,t,bend,arm);
            float lateral=clamp(side*dot(radial,f->torso.right),0,1);
            if(arm){
                // The deltoid wraps over the humeral head and tapers
                // toward the insertion. Leave the inner axilla recessed.
                float head=ridge((t-.19f)/.26f);
                float dome=clamp(lateral+.57f*dot(radial,f->torso.up),0,1);
                float roll=dot(radial,f->torso.front);
                detail+=head*(.010f*dome+.005f*cap.load*(dome+.48f*roll*cap.reach)-.006f);
                detail-=.004f*ridge((t-.47f)/.24f)*(1-dome);
            }else detail+=proximal*lateral*.008f*(.55f+glide);
            float anterior=dot(radial,f->torso.front)*(arm?1.f:-1.f);
            float contraction=drive->activation[anterior>0?0:1];
            if(t<1)detail+=.005f*contraction*anterior*anterior*4*t*(1-t);
            float compression=clamp(dot(radial,fold)*2.7f,0,1);
            float foldZone=1/(1+37*(t-1)*(t-1));
            float wave=sine((arm?63.f:72.f)*(t-1)+2.3f*s+1.6f*c);
            float crease=.0018f*sine(32*t+3*c)+foldZone*(.0016f+compression*.006f+
                bend*.0023f)*wave;
            float stretch=(1-.19f*compression+.055f*bend*4*flex*(1-flex))*w;
            Vec move=fibreOffset(&band->skin,u,c,s,cut.x);
            Vec p=add(origin,mul(x,c*cut.x*stretch+move.x));
            p=add(p,mul(y,s*cut.y*stretch+move.y));
            p=add(add(p,mul(along,move.z)),mul(radial,w*detail));
            if(arm&&t<CAP_END)p=sleeveCap(e->p[rim[i]],p,span,tangent,s,t/CAP_END);
            if(!arm&&!j)p=mixV(e->p[lo[i]],p,.78f);
            hi[i]=point(e,p,attachment(arm,side,t,c,s,x,y,along));
            if(t<2){
                Garment *g=e->cloth+hi[i];
                int rootJoint=(arm?D_SHOULDER:D_HIP)+k,bendJoint=(arm?D_ELBOW:D_KNEE)+k;
                int distal=(arm?D_WRIST:D_ANKLE)+k;
                float upper=arm?.307f:.438f,lower=arm?.267f:.438f;
                float axial=t<=1?t*upper:upper+u*lower;
                // A neutral sleeve has a long outer crown and a shorter
                // underarm. Preserve these lengths when raising the arm.
                if(arm&&t<CAP_END){
                    float v=t/CAP_END;
                    axial+=(.022f-.078f*s)*(1-v)*(1-v)*(1+v);
                }
                g->panel=2+arm*2+k;g->upstream=j?lo[i]+1:0;
                g->rest=vec(c*cut.x*w,s*cut.y*w,axial*map->scene.height);
                panelMotion(g,f->cloth+(t<=1?rootJoint:bendJoint),f->cloth+(t<=1?bendJoint:distal),u);
                g->fold=crease;
                g->ease=t>1.91f?.0021f:arm?.0039f:.0047f;
            }
        }
        int cloth=arm?(t>1.91f?CUFF:COAT):TROUSER;
        for(int i=0;i<LIMB;i++)strip(e,lo,hi,i,LIMB,cloth);
    }
    Vec tip=f->pos[(arm?D_HAND:D_TOE)+k];
    Vec direction=unit(sub(tip,end));
    x=carry(x,axis,direction);
    Vec y=cross(direction,x);
    for(int j=0;j<3;j++){
        int *lo=rows[(count+j)&1],*hi=rows[1-((count+j)&1)];
        Vec o=mixV(end,tip,(j+1)*(arm?.17f:.29f));
        float r=arm?.013f:.02f;
        for(int i=0;i<LIMB;i++){
            float angle=2*PI*i/LIMB;
            hi[i]=point(e,add(o,add(mul(x,r*cosine(angle)),mul(y,r*sine(angle)))),
                attachment(arm,side,2,.4f*cosine(angle),.4f*sine(angle),x,y,direction));
        }
        for(int i=0;i<LIMB;i++)strip(e,lo,hi,i,LIMB,arm?SKIN_TONE:SOLE);
    }
    closeTip(e,rows[1-(count&1)],LIMB,mixV(end,tip,arm?.59f:.93f),arm?SKIN_TONE:SOLE);
}
static void poseEnvelope(Envelope *e,const DropMap *map,float breath,const Expression *cues,const Shape *shape){
    e->nodes=e->faces=0;
    trunk(e,map,breath,cues,shape);
    for(int k=0;k<2;k++){
        limb(e,map,0,k);
        limb(e,map,1,k);
    }
}
static void build(Envelope *e,const DropMap *map,float breath){poseEnvelope(e,map,breath,NULL,NULL);}
static BodySolid *driveVolume(Envelope *e,const DropMap *map){
    BodySolid *solid=beginSolid(map);
    for(int i=0;i<e->nodes;i++){
        Vec p=e->p[i],q=p,n=unit(e->normal[i]);
        warpGel(map,p,&q,&n);
        Vec shift=sub(q,p);
        // Keep the local high-frequency skin response. Only its deeper
        // component flows through the shared shoulder and pelvis nodes.
        transmitSolid(solid,e->binding+i,mul(shift,.58f));
        e->p[i]=add(p,mul(shift,.42f));
        e->normal[i]=n;
    }
    commitTraction(solid);
    relaxSolid(solid,4);
    return solid;
}
// Each undirected edge occurs twice with opposite winding. Only its
// increasing half is processed. The diagonal constrains in-plane shear.
static void seam(Envelope *e,int i,int j,BOOL bending){
    if(!bending&&i>=j)return;
    Garment *a=e->cloth+i,*b=e->cloth+j;
    if(!a->ease||!b->ease)return;
    Vec d=sub(b->sheet,a->sheet),rest=sub(b->cut,a->cut);
    float len=root(dot(d,d));
    if(len<.00001f)return;
    float target=root(dot(rest,rest)),weight=.30f;
    if(a->panel==b->panel){
        // Preserve the actor's neutral pattern. Allow gathering along
        // the warp. A bias edge can shear more than warp or weft.
        Vec pattern=sub(b->rest,a->rest);
        float cut=root(dot(pattern,pattern));
        float axial=pattern.z*pattern.z/(dot(pattern,pattern)+1.e-10f);
        float bias=4*axial*(1-axial);
        target=cut*(1+.018f*axial);
        weight=bending?.064f:.30f+.06f*axial-.16f*bias;
    }
    float strain=clamp((len-target)/len,-.42f,.42f);
    float step=clamp(weight*(strain>0?1:.41f)*strain*len,-.0018f,.0018f);
    Vec pull=mul(d,step/len);
    float split=clamp(2*a->ease/(a->ease+b->ease),.42f,1.58f);
    a->sheet=add(a->sheet,mul(pull,split));
    b->sheet=sub(b->sheet,mul(pull,2-split));
}
// Shortening between adjacent rows feeds a wrinkle. Its amplitude
// follows geometric slack, while its phase stays in fabric coordinates.
static void gather(Envelope *e,Garment *g){
    if(!g->upstream)return;
    const Garment *a=e->cloth+g->upstream-1;
    Vec cut=sub(g->rest,a->rest),arc=sub(g->cut,a->cut);
    float length=root(dot(cut,cut));
    if(length<.005f||length>.11f)return;
    g->strain=clamp(root(dot(arc,arc))/length-1,-.6f,.6f);
    float gather=clamp(.035f-g->strain,0,.5f);
    float taut=clamp(g->strain*3.2f,0,1);
    float amplitude=clamp(length*root(gather)*.48f,0,.007f);
    float turn=dot(g->drift,unit(arc));
    float phase=98*g->rest.z+38*g->rest.x+16*g->rest.y-62*turn;
    float wave=sine(phase)+.31f*sine(1.67f*phase+.6f);
    g->fold=clamp((1-.81f*taut)*g->fold+amplitude*wave,-.0075f,.010f);
}
static Vec dermis(const Envelope *e,int i,const BodySolid *solid){
    const Garment *g=e->cloth+i;
    Vec skin=add(e->p[i],readSolid(solid,e->binding+i));
    return sub(add(skin,g->shear),mul(e->normal[i],g->ease+g->indent));
}
static Vec tangent(Vec d,Vec n){return sub(d,mul(n,dot(d,n)));}
// Outer face of the cloth relative to the skin, in metres. A folded
// edge, lined coat, sleeve and trousers have different unloaded loft.
static float fabricDepth(const Garment *g){
    int material=g->ease<.0025f?FOLDED_EDGE:g->panel==1?LINED_COAT:g->panel>=4?SHIRT_SLEEVE:PANT_LEG;
    return clothDepth(material,g->indent);
}
static Vec limitSlide(Vec v,float radius){
    float square=dot(v,v);
    return square>radius*radius?mul(v,radius/root(square)):v;
}
// Use the replayable velocity relative to the limb. Only motion along
// the skin reduces static friction, not an inward impact.
static float tangentSpeed2(Vec rate,Vec n){
    Vec v=tangent(rate,n);
    return dot(v,v);
}
// One unilateral constraint. The correction left after skin compliance
// is applied to the sheet, including when the shallow layer saturates.
// Return the opposite, deeper traction for the tetrahedral solve.
static Vec pressFabric(Garment *g,Vec skin,Vec n,float feedback){
    Vec delta=sub(g->sheet,skin);
    float push=clamp(fabricDepth(g)-dot(delta,n),0,.009f);
    if(push<=0)return vec(0,0,0);
    float grip=(g->ease<.0025f?.64f:.50f)+.10f*clamp(g->strain*6,0,1);
    Vec friction=limitSlide(tangent(delta,n),push*grip*clothGrip(g->speed2));
    Vec force=sub(mul(n,push),friction);
    Vec before=g->shear;
    float depth=g->indent;
    g->shear=limitSlide(add(before,mul(friction,.14f*feedback)),.0016f);
    g->indent=clamp(depth+.14f*push*feedback,0,.0032f);
    Vec shallow=sub(sub(g->shear,before),mul(n,g->indent-depth));
    Vec deep=mul(force,-.22f*feedback);
    g->sheet=add(g->sheet,add(force,add(shallow,deep)));
    return deep;
}
// Reproject against the solved skin. Positive pleats need room, but
// tight hems and stretched panels cannot float away with the inertia.
static Vec fitFabric(Garment *g,Vec skin,Vec n){
    Vec d=sub(g->sheet,skin);
    float slack=1-clamp(g->strain*4,0,1);
    float free=g->ease<.0025f?.0015f:.0035f;
    float loft=g->ease+free*(.25f+.75f*slack)+slack*clamp(g->fold,0,free*2);
    float gap=clamp(dot(d,n),fabricDepth(g),loft);
    Vec slip=limitSlide(tangent(d,n),clamp(g->ease*2.9f,.005f,.013f));
    g->sheet=add(skin,add(slip,mul(n,gap)));
    g->occlusion=clamp((g->ease-gap)*24+g->indent*19,-.045f,.16f);
    return slip;
}
static void dress(Envelope *e,const DropMap *map,BodySolid *solid,float feedback,SolidStats *stats){
    for(int i=0;i<e->nodes;i++){
        Garment *g=e->cloth+i;
        if(!g->ease)continue;
        // Tighter cuffs anchor the weave. A layer can move freely in
        // the air gap until its normal constraint becomes active.
        float free=clamp(g->ease*230-.31f,.12f,1);
        gather(e,g);
        Vec n=e->normal[i],move=mul(g->drift,free);
        g->speed2=tangentSpeed2(g->rate,n);
        g->sheet=add(g->cut,add(move,mul(n,g->fold)));
        g->sheet=mixV(g->sheet,e->p[i],.21f);
    }
    for(int pass=0;pass<4;pass++){
        for(int j=0;j<e->faces;j++){
            Patch t=e->face[pass&1?e->faces-1-j:j];
            seam(e,t.a,t.b,FALSE);seam(e,t.b,t.c,FALSE);seam(e,t.c,t.a,FALSE);
        }
        // Second-neighbour bending resists folding back onto the
        // previous row, without a shortcut across a sewn armhole.
        for(int i=0;i<e->nodes;i++){
            int j=e->cloth[i].upstream-1;
            if(j<0)continue;
            int k=e->cloth[j].upstream-1;
            if(k>=0)seam(e,i,k,TRUE);
        }
        for(int i=0;i<e->nodes;i++){
            Garment *g=e->cloth+i;
            if(!g->ease)continue;
            Vec n=e->normal[i];
            // Let a buckle lose amplitude under tension, without
            // flattening every fold during the shear iterations.
            float height=dot(sub(g->sheet,g->cut),n);
            float restore=clamp(g->fold-height,-.004f,.004f);
            g->sheet=add(g->sheet,mul(n,.36f*restore));
            g->sheet=clipDrop(map,g->sheet);
            Vec deep=pressFabric(g,dermis(e,i,solid),n,feedback);
            if(dot(deep,deep)>0)transmitSolid(solid,e->binding+i,deep);
        }
        commitTraction(solid);
        relaxSolid(solid,2);
    }
    if(stats)*stats=measureSolid(solid);
    for(int i=0;i<e->nodes;i++){
        Garment *g=e->cloth+i;
        Vec n=e->normal[i],skin=dermis(e,i,solid);
        if(g->ease){
            Vec slip=fitFabric(g,skin,n);
            if(stats){
                if(g->indent>.000001f)stats->contacts++;
                if(g->indent>stats->indent)stats->indent=g->indent;
                float shift=root(dot(slip,slip));
                if(shift>stats->slip)stats->slip=shift;
            }
        }
        e->p[i]=clipDrop(map,g->ease?g->sheet:skin);
    }
}
static void fitSurface(Envelope *e,const DropMap *map,SolidStats *stats){
    BodySolid *solid=driveVolume(e,map);
    dress(e,map,solid,1,stats);
    for(int i=0;i<e->nodes;i++){
        e->normal[i]=vec(0,0,0);
    }
    for(int j=0;j<e->faces;j++){
        Patch t=e->face[j];
        accumulate(e,t.a,t.b,t.c);
    }
}
static Envelope surface;
// A bounded subdivision scratchpad shared by successive actors. Each
// material seam uses the same vertex on both sides. Keep one directed edge
// per undirected pair until its opposite face supplies the fourth sample.
typedef struct {int to,next,opposite,cloth,from,low;} Edge;
typedef struct {
    Edge edge[3*SHELL_NODES];
    int head[SHELL_NODES],degree[SHELL_NODES];
    BOOL crease[SHELL_NODES];
    Vec p[4*SHELL_NODES],normal[4*SHELL_NODES];
    Vertex vertex[4*SHELL_NODES];
    Patch face[4*FACES];
    int nodes,faces,pairs;
} Refined;
static Refined dense;
// A free sheet rounds out under subdivision. Keep pressed folds close
// to their resolved positions rather than averaging across a contact.
static float smoothing(float indent){
    return 1-.78f*clamp(indent*600,0,1);
}
static int bisect(Refined *d,const Envelope *e,int a,int b,int c,int cloth){
    int low=minI(a,b),high=maxI(a,b);
    for(int j=d->head[low];j>=0;j=d->edge[j].next){
        Edge *v=d->edge+j;
        if(v->to!=high)continue;
        if(v->from!=b)return -1;
        v->from=-1;
        int index=e->nodes+j;
        if(v->cloth==cloth){
            // Damped Loop weights leave some of the original cloth relief.
            Vec across=mixV(e->p[v->opposite],e->p[c],.5f);
            float indent=.5f*(e->cloth[a].indent+e->cloth[b].indent);
            d->p[index]=mixV(d->p[index],across,.17f*smoothing(indent));
        }else d->crease[a]=d->crease[b]=TRUE;
        d->pairs++;
        return index;
    }
    int index=d->nodes++,j=index-e->nodes;
    if(j>=COUNT(d->edge))return -1;
    d->edge[j]=(Edge){high,d->head[low],c,cloth,a,low};
    d->head[low]=j;
    d->p[index]=mixV(e->p[a],e->p[b],.5f);
    d->p[a]=add(d->p[a],e->p[b]);d->degree[a]++;
    d->p[b]=add(d->p[b],e->p[a]);d->degree[b]++;
    return index;
}
static BOOL refine(Refined *d,const Envelope *e){
    d->nodes=e->nodes;d->faces=d->pairs=0;
    for(int j=0;j<e->nodes;j++){
        d->head[j]=-1;d->degree[j]=0;d->crease[j]=FALSE;d->p[j]=vec(0,0,0);
    }
    for(int i=0;i<e->faces;i++){
        Patch p=e->face[i];
        int ab=bisect(d,e,p.a,p.b,p.c,p.cloth);
        int bc=bisect(d,e,p.b,p.c,p.a,p.cloth);
        int ca=bisect(d,e,p.c,p.a,p.b,p.cloth);
        if(ab<0||bc<0||ca<0)return FALSE;
        d->face[d->faces++]=(Patch){p.a,ab,ca,p.cloth};
        d->face[d->faces++]=(Patch){p.b,bc,ab,p.cloth};
        d->face[d->faces++]=(Patch){p.c,ca,bc,p.cloth};
        d->face[d->faces++]=(Patch){ab,bc,ca,p.cloth};
    }
    if(d->pairs!=d->nodes-e->nodes||d->faces!=2*d->nodes-4)return FALSE;
    for(int j=0;j<e->nodes;j++){
        if(d->degree[j]<3)return FALSE;
        Vec average=mul(d->p[j],1.f/d->degree[j]);
        d->p[j]=mixV(e->p[j],average,d->crease[j]||d->degree[j]>8?0:.24f*smoothing(e->cloth[j].indent));
    }
    memset(d->normal,0,d->nodes*sizeof(Vec));
    for(int i=0;i<d->faces;i++){
        Patch t=d->face[i];
        Vec n=cross(sub(d->p[t.b],d->p[t.a]),sub(d->p[t.c],d->p[t.a]));
        d->normal[t.a]=add(d->normal[t.a],n);
        d->normal[t.b]=add(d->normal[t.b],n);
        d->normal[t.c]=add(d->normal[t.c],n);
    }
    return TRUE;
}
// Use material coordinates, including at the folded collar and at
// subdivision midpoints. A turn must not drag pores over the tendons.
static Vertex neckTexture(Vertex v,const Envelope *e,int i){
    Vec uv;
    if(i<e->nodes)uv=e->cloth[i].rest;
    else{
        const Edge *edge=&dense.edge[i-e->nodes];
        uv=mixV(e->cloth[edge->low].rest,e->cloth[edge->to].rest,.5f);
    }
    v.u=uv.x;v.v=uv.y;v.bounce=uv.z;
    return v;
}
// A gathered fold hides part of the diffuse sky. Estimate its horizon
// on both sides of each material edge after contact and subdivision.
// The two incident triangles visit opposite ends of the edge.
static void foldShadow(Vertex *v,int i,int j,Vec n){
    Vec d=sub(v[j].p,v[i].p);
    float length2=dot(d,d);
    float rise=dot(n,d);
    if(rise<=0||length2>.0064f)return;
    float horizon=rise/root(length2+.000004f);
    v[i].bounce-=clamp(horizon-.048f,0,.65f)*.091f;
}
// Lay each sleeve and trouser leg down next to its seam in the standing
// cutting pattern before interpolating a sewn edge. Local panel metres
// alone would stretch a whole metre of weave across the first triangle.
static Vec patternPoint(const Garment *g,const DropMap *map){
    Vec p=g->rest;
    if(g->panel<2)return p;
    float side=(g->panel&1)?1.f:-1.f;
    if(g->panel>=4)return vec(side*(.174f*map->scene.width+p.y),side*p.x,1.394f*map->scene.height-p.z);
    return vec(side*.09f*map->scene.width+p.x,-p.y,.961f*map->scene.height-p.z);
}
static void drawSurface(Rig *r,Envelope *e,const U32 *palette){
    // Finish deformation before subdivision. Contact shading is sampled
    // only once at a shared vertex, including at the armhole and crotch.
    BOOL full=r->detail>=2&&refine(&dense,e);
    Vec *points=full?dense.p:e->p,*normals=full?dense.normal:e->normal;
    Vertex *v=full?dense.vertex:e->vertex;
    Patch *patch=full?dense.face:e->face;
    int nodes=full?dense.nodes:e->nodes,faces=full?dense.faces:e->faces;
    static Vec clothNormals[4*SHELL_NODES];
    if(!full)dense.nodes=dense.faces=0;
    for(int i=0;i<nodes;i++){
        Vec p=points[i],n=unit(normals[i]);
        v[i]=sample(r,p,n,p.x*2+p.y,p.z*2);
        if(r->drop){
            clothNormals[i]=normalOf(r,n);
            int j=i<e->nodes?i:dense.edge[i-e->nodes].to;
            const Garment *g=e->cloth+j;
            Vec uv=patternPoint(g,r->drop);
            float shade=g->occlusion;
            if(i>=e->nodes){
                const Garment *a=e->cloth+dense.edge[i-e->nodes].low;
                if(g->ease&&a->ease)uv=mixV(uv,patternPoint(a,r->drop),.5f);
                else if(a->ease){uv=patternPoint(a,r->drop);g=a;}
                shade=.5f*(shade+a->occlusion);
            }
            if(g->ease){
                v[i].u=uv.x*1.63f+uv.y*.8f;v[i].v=uv.z*1.72f;
                v[i].bounce-=shade;
                v[i].light*=.78f;
            }
        }
    }
    if(r->drop)for(int i=0;i<faces;i++){
        Patch t=patch[i];
        if(t.cloth>COLLAR)continue;
        foldShadow(v,t.a,t.b,clothNormals[t.a]);
        foldShadow(v,t.b,t.c,clothNormals[t.b]);
        foldShadow(v,t.c,t.a,clothNormals[t.c]);
    }
    // Keep the volume solver's cap closed. In the visible mesh replace
    // only the cap beyond this row. Every split edge is a real boundary
    // vertex, including its post-contact Loop displacement.
    enum { BRIDGE_ROW=25 };
    BOOL join=r->drop&&r->makeup;
    if(join){
        Vertex *base=beginCervical(r->makeup,full?2*RING:RING);
        for(int i=0;i<RING;i++){
            int a=e->torso[BRIDGE_ROW][i],b=e->torso[BRIDGE_ROW][(i+1)%RING];
            base[full?2*i:i]=neckTexture(v[a],e,a);
            cervicalNormal(r->makeup,full?2*i:i,clothNormals[a],FALSE);
            if(full){
                int edge=dense.head[minI(a,b)];
                while(edge>=0&&dense.edge[edge].to!=maxI(a,b))edge=dense.edge[edge].next;
                if(edge<0)ExitProcess(ERROR_INVALID_DATA);
                int j=e->nodes+edge;
                base[2*i+1]=neckTexture(v[j],e,j);
                cervicalNormal(r->makeup,2*i+1,clothNormals[j],FALSE);
            }
        }
    }
    for(int i=0;i<faces;i++){
        Patch t=patch[i];
        if(t.cloth==NECK_SKIN&&r->makeup){
            Patch parent=e->face[full?i/4:i];
            if(join&&maxI(parent.a,maxI(parent.b,parent.c))>=e->torso[BRIDGE_ROW+1][0])continue;
            emit(r,neckTexture(v[t.a],e,t.a),neckTexture(v[t.b],e,t.b),
                neckTexture(v[t.c],e,t.c),palette[NECK_SKIN],NECK_MAP);
        }else emit(r,v[t.a],v[t.b],v[t.c],palette[t.cloth],
            t.cloth==SKIN_TONE||t.cloth==NECK_SKIN?PORE:t.cloth==SOLE?LEATHER:t.cloth==COLLAR?RIB:CLOTH);
    }
}
SolidStats measureEnvelope(const DropMap *map,float breath){
    SolidStats stats;
    build(&surface,map,breath);
    fitSurface(&surface,map,&stats);
    return stats;
}
// Reuse the authored silhouette (including the seated hem, breathing and
// body proportions) at fixed material rows, even when a cut moves.
static CoatCut profileAt(const BodyFit *fit,int row){
    const CoatCut *cuts=fit->profile;
    if(row<5)return cuts[row-2];
    if(row==21)return cuts[fit->count-1];
    float z=chest[row].along;
    float lift=clamp((1.12f-z)/.157f,0,1);
    z+=lift*(cuts[2].t-.963f);
    int j=3;
    while(j+1<fit->count&&cuts[j].t<z)j++;
    CoatCut a=cuts[j-1],b=cuts[j];
    float u=clamp((z-a.t)/(b.t-a.t),0,1);
    return (CoatCut){a.t+u*(b.t-a.t),a.width+u*(b.width-a.width),
        a.depth+u*(b.depth-a.depth),a.front+u*(b.front-a.front)};
}
static Vec spinePoint(const BodyFit *fit,Vec p){
    Vec n=vec(0,0,1);
    return fittedPoint(fit,spineSurface(fit->trunk->spine,p,&n));
}
static void fittedTrunk(Envelope *e,const BodyFit *fit){
    float w=fit->width,seat=fit->trunk->seated;
    const FibreField *field=fit->body->field;
    for(int i=0;i<=21;i++){
        int *row=e->torso[i];
        CoatCut v=i<2?(CoatCut){0}:profileAt(fit,i);
        for(int j=0;j<RING;j++){
            int at=(j+4)%16;
            if(i>PIT&&i<TOP&&at>0&&at<8)continue;
            float angle=2*PI*j/RING,c=cosine(angle),s=sine(angle);
            Vec p;
            if(i<2){
                float back=clamp(-s,0,1);
                float drive=field->bank[c>0].path[GLUTEUS].belly;
                float rise=seat*(.055f+.023f*s);
                p=vec(c*(i?.163f:.152f)*w,(s*(i?.114f:.103f)-.006f)*w,
                    (i?.911f:.892f)+rise);
                p.y-=.009f*drive*back*back*(1-.75f*seat);
            }else{
                p=coatVertex(fit->body,v,w,angle);
                if(i==PIT&&at<=8)p.x-=.030f*w*c*c*c*c*c;
                if(i==TOP&&at<=8)p.z+=.006f*c*c;
            }
            row[j]=point(e,spinePoint(fit,p),(Binding){0});
        }
        if(i)for(int j=0;j<RING;j++){
            if(i>PIT&&i<=TOP&&(j+4)%16<8)continue;
            strip(e,e->torso[i-1],row,j,RING,i<3?TROUSER:i==3?CUFF:COAT);
        }
    }
    closeTip(e,e->torso[21],RING,spinePoint(fit,vec(0,0,1.504f)),COAT);
    for(int i=1;i<8;i++){
        float t=(i-4)*.25f;
        Vec p=vec(0,(.103f*t-.006f)*w,.859f+.033f*t*t+seat*(.055f+.023f*t)*t*t);
        e->bridge[i]=point(e,spinePoint(fit,p),(Binding){0});
    }
}
// Muscle crests are directional: the two gastrocnemius heads run to
// different stations and the vastus medialis reaches below the lateral
// head. Subtract the ring mean before fitting the cloth over the skin.
static float crest(float u,float at,float span){
    float t=(u-at)/span;
    float w=clamp(1-t*t,0,1);
    return w*w;
}
static float legContour(const TensilePath *p,int lower,float u,float lateral,float front){
    float f=clamp(front,0,1),b=clamp(-front,0,1);
    float medial=clamp(-lateral,0,1),outer=clamp(lateral,0,1);
    float shape;
    if(!lower){
        float rectus=p[RECTUS_FEMORIS].belly,vasti=p[VASTI].belly;
        float ham=p[HAMSTRINGS].belly;
        shape=(.003f+.006f*rectus)*crest(u,.46f-.06f*rectus,.44f)*f*f*f;
        shape+=(.004f+.005f*vasti)*(.5f+.5f*f)*
            (medial*crest(u,.78f-.05f*vasti,.23f)+outer*crest(u,.49f,.42f));
        shape+=(.003f+.006f*ham)*b*b*(.75f+.25f*lateral)*crest(u,.48f-.06f*ham,.46f);
    }else{
        float calf=p[GASTROCNEMIUS].belly,sole=p[SOLEUS].belly;
        shape=(.005f+.008f*calf)*b*(.25f+.75f*b)*
            ((.5f-.46f*lateral)*crest(u,.35f-.05f*calf,.34f)+(.5f+.46f*lateral)*crest(u,.26f-.04f*calf,.26f));
        shape+=(.003f+.004f*sole)*b*crest(u,.53f-.04f*sole,.36f);
        shape+=(.002f+.004f*p[TIBIALIS].belly)*f*f*(.56f+.44f*lateral)*crest(u,.38f,.36f);
    }
    return shape*clamp(12*u*(1-u),0,1);
}
static void fittedLeg(Envelope *e,const BodyFit *fit,int k){
    const LegPose *leg=fit->motion->leg+k;
    const FibreField *field=fit->body->field;
    const Fabric *panel=fit->trunk->outfit+LEG_PANEL+k;
    float side=k?1.f:-1.f;
    Vec thigh=sub(leg->knee,leg->hip),shin=sub(leg->ankle,leg->knee);
    Vec a=unit(thigh),b=unit(shin),axis=vec(0,0,-1),x=vec(1,0,0);
    float bend=clamp(.5f-.5f*dot(a,b),0,1);
    float h=.13f+.31f*bend;
    int rows[2][LIMB];
    outlet(e,rows[0],0,k);
    for(int j=0;j<COUNT(pants);j++){
        int *lo=rows[j&1],*hi=rows[1-(j&1)];
        Cut v=pants[j];
        float t=v.along+.084f*fit->trunk->seated*clamp(1-v.along/.8f,0,1);
        int lower=t>1;
        float u=t-lower,d=t-1,r=clamp(.5f+.5f*d/h,0,1);
        // Integrate a linearly blending tangent across the knee, retaining
        // both bone lengths and the exact hip and ankle positions.
        Vec centre=add(leg->knee,add(mul(thigh,d),mul(sub(shin,thigh),d<h?h*r*r:d)));
        Vec along=unit(mixV(a,b,r));
        x=carry(x,axis,along);axis=along;
        Vec y=cross(x,along);
        centre=add(centre,mul(y,.003f*crest(t,1,.29f)-.008f*crest(t,1.39f,.36f)));
        float growth=1+.052f*(lower?leg->calfDrive:leg->thighDrive)*crest(u,.36f,.37f);
        const FibreBand *band=field->side[k]+(lower?SOFT_CALF:SOFT_THIGH);
        float shape[LIMB],c[LIMB],s[LIMB],sum=0;
        for(int i=0;i<LIMB;i++){
            float angle=2*PI*i/LIMB;
            c[i]=side*cosine(angle);s[i]=-side*sine(angle);
            shape[i]=legContour(field->bank[k].path,lower,u,side*c[i],s[i]);
            sum+=shape[i];
        }
        for(int i=0;i<LIMB;i++){
            Vec radial=add(mul(x,c[i]),mul(y,s[i]));
            float extra=jointContour(radial,a,b,y,t,bend,0)+shape[i]-sum/LIMB;
            // Shorten the inner fold under deep flexion, leave the cap full.
            float inner=clamp(-dot(radial,sub(a,b)),0,1);
            extra-=.018f*inner*bend*crest(t,1,.34f);
            TrouserRing ring={centre,x,y,along,v.x/growth+extra,v.y*growth+extra};
            Vec p=trouserVertex(fit->trunk,panel,band,leg,&ring,lower,u,c[i],s[i],fit->width);
            hi[i]=point(e,p,(Binding){0});
        }
        for(int i=0;i<LIMB;i++)strip(e,lo,hi,i,LIMB,TROUSER);
    }
    closeTip(e,rows[COUNT(pants)&1],LIMB,add(leg->ankle,mul(b,.018f)),TROUSER);
}
static void fittedArm(Envelope *e,const BodyFit *fit,int k){
    static Vec cloth[COUNT(sleeve)*LIMB];
    float cuts[COUNT(sleeve)];
    for(int i=0;i<COUNT(sleeve);i++)cuts[i]=sleeve[i].along;
    sleeveRings(fit,k,cuts,COUNT(sleeve),cloth,LIMB);
    int rows[2][LIMB];
    outlet(e,rows[0],1,k);
    for(int j=0;j<COUNT(sleeve);j++){
        int *lo=rows[j&1],*hi=rows[1-(j&1)];
        for(int i=0;i<LIMB;i++)hi[i]=point(e,cloth[j*LIMB+i],(Binding){0});
        for(int i=0;i<LIMB;i++)strip(e,lo,hi,i,LIMB,cuts[j]>1.86f?CUFF:COAT);
    }
    const ArmJoints *arm=fit->arm+k;
    Vec p=add(arm->wrist,mul(unit(sub(arm->wrist,arm->elbow)),.009f));
    closeTip(e,rows[COUNT(sleeve)&1],LIMB,fittedPoint(fit,p),CUFF);
}
void fittedBody(const BodyFit *fit,U32 coat,U32 trim,U32 trousers){
    Envelope *e=&surface;
    e->nodes=e->faces=0;
    fittedTrunk(e,fit);
    for(int k=0;k<2;k++){
        fittedLeg(e,fit,k);
        fittedArm(e,fit,k);
    }
    U32 palette[COLOURS]={coat,trim,trousers};
    drawSurface(fit->stance,e,palette);
}

// A folded edge follows the solved material positions, including the
// indentation produced by shoulder loading. Share the inner edge with
// the inset shirt instead of spanning the deformed chest with a chord.
static void facing(Rig *r,const Envelope *e,int side,U32 coat,U32 trim){
    Vec previous={0},last={0};
    for(int i=11;i<=20;i++){
        int a=e->torso[i][8+side],b=e->torso[i][8+side*2];
        Vec n=unit(e->normal[b]);
        Vec edge=add(e->p[b],mul(n,.0021f));
        Vec top=add(mixV(e->p[b],e->p[a],.12f),mul(n,.0032f));
        edge=clipDrop(r->drop,edge);top=clipDrop(r->drop,top);
        if(i>11){
            rod(r,previous,edge,.0019f,.0019f,mixColor(trim,0x100a09,90),CLOTH,5);
            rod(r,last,top,.00082f,.00082f,mixColor(coat,0xd79e79,59),CLOTH,4);
        }
        last=top;previous=edge;
    }
}
void continuousBody(Rig *stance,float breath,U32 coat,U32 trim,U32 trousers,U32 skin,U32 shirt){
    Envelope *e=&surface;
    U32 palette[COLOURS]={coat,trim,trousers,shirt,skin,0x513328,skin};
    poseEnvelope(e,stance->drop,breath,&stance->expression,stance->makeup?stance->shape:NULL);
    fitSurface(e,stance->drop,NULL);
    Rig r=*stance;
    r.scale.z=1;r.envelope=FALSE; // local gel and stage already applied
    drawSurface(&r,e,palette);
    if(r.detail)for(int k=-1;k<=1;k+=2)facing(&r,e,k,coat,trim);
    for(int i=3;i<=11;i++){
        Vec a=e->p[e->torso[i-1][8]],b=e->p[e->torso[i][8]];
        rod(&r,a,b,.0016f,.0016f,trim,SOLID,5);
        if(i==4||i==7||i==10){
            Vec p=add(b,mul(stance->drop->sample->torso.right,.012f));
            oval(&r,p,vec(.005f,.005f,.005f),0xb98b54|METAL,SOLID,8,4);
        }
    }
}

// Each edge must be used exactly twice, with opposite winding. Walk the
// actual adjacency as well: Euler characteristic alone misses loose parts.
static BOOL topology(int nodes,int faces,const Patch *patch){
    enum { LIMIT=4*SHELL_NODES };
    static int edge[LIMIT][40],count[LIMIT],queue[LIMIT];
    static BOOL seen[LIMIT];
    memset(count,0,sizeof count);memset(seen,0,sizeof seen);
    for(int j=0;j<faces;j++){
        Patch face=patch[j];
        int id[]={face.a,face.b,face.c};
        for(int k=0;k<3;k++){
            int a=id[k],b=id[(k+1)%3];
            if(a==b||count[a]>=COUNT(edge[a]))return FALSE;
            for(int n=0;n<count[a];n++)if(edge[a][n]==b)return FALSE;
            edge[a][count[a]++]=b;
        }
    }
    int tail=1;
    queue[0]=0;seen[0]=TRUE;
    for(int head=0;head<tail;head++){
        int a=queue[head];
        for(int i=0;i<count[a];i++){
            int b=edge[a][i],j=0;
            while(j<count[b]&&edge[b][j]!=a)j++;
            if(j==count[b])return FALSE;
            if(!seen[b]){queue[tail++]=b;seen[b]=TRUE;}
        }
    }
    return tail==nodes&&faces==2*nodes-4;
}
// Exercise the render path itself, before another actor can reuse the arena.
BOOL checkDenseSurface(BOOL audit){
    if(!dense.nodes||dense.faces!=4*surface.faces)return FALSE;
    for(int i=0;i<dense.faces;i++){
        Patch t=dense.face[i];
        Vec a=dense.vertex[t.a].p;
        Vec u=sub(dense.vertex[t.b].p,a),v=sub(dense.vertex[t.c].p,a);
        Vec n=cross(u,v);
        if(!(dot(n,n)>1.e-21f&&dot(u,u)<.09f&&dot(v,v)<.09f))return FALSE;
    }
    if(audit){
        if(!topology(surface.nodes,surface.faces,surface.face)||
           !topology(dense.nodes,dense.faces,dense.face))return FALSE;
        WCHAR msg[128];
        wsprintfW(msg,L"Surface: %d -> %d shared vertices, %d paired edges, %d triangles\r\n",
            surface.nodes,dense.nodes,3*dense.faces/2,dense.faces);
        logLine(msg);
    }
    return TRUE;
}
// A seek may change geometry and pressure, never the stitch indices
// or material boundaries of a continuous take.
BOOL checkContactMesh(U32 *stamp,BOOL first){
    const Envelope *e=&surface;
    if(!e->nodes||!dense.nodes||dense.faces!=4*e->faces)return FALSE;
    U32 signature=digest(e->face,e->faces*sizeof(Patch));
    if(first){
        *stamp=signature;
        if(!topology(e->nodes,e->faces,e->face)||!topology(dense.nodes,dense.faces,dense.face))return FALSE;
        WCHAR line[124];
        wsprintfW(line,L"Bridge %d -> %d vertices, %d triangles, seam signature %08x\r\n",
            e->nodes,dense.nodes,dense.faces,signature);logLine(line);
    }
    if(*stamp!=signature)return FALSE;
    for(int j=0;j<dense.nodes;j++){
        Vec p=dense.p[j],n=dense.normal[j];
        if(!(p.z>=0&&dot(p,p)<80&&dot(n,n)>=0&&dot(n,n)<1))return FALSE;
    }
    // This audit consumes the scratch mesh. A missed draw on the next
    // frame must fail instead of silently inspecting this pose again.
    dense.nodes=dense.faces=0;
    return TRUE;
}
static BOOL fabricTests(void){
    Vec n=vec(0,0,1),skin=vec(0,0,0);
    Garment leg={.panel=2,.ease=.0047f},coat={.panel=1,.ease=.0051f};
    Garment cuff={.panel=4,.ease=.0021f},armPanel={.panel=4,.ease=.0039f};
    if(!(fabricDepth(&coat)>fabricDepth(&armPanel)&&fabricDepth(&armPanel)>fabricDepth(&leg)))return FALSE;
    // A detached sleeve transfers no shear. A closed, sticking contact
    // must correct the entire relative slip across the three layers.
    armPanel.sheet=vec(.001f,0,.004f);
    Vec deep=pressFabric(&armPanel,skin,n,1);
    if(dot(deep,deep)!=0||armPanel.shear.x!=0||armPanel.indent!=0||armPanel.sheet.x!=.001f)return FALSE;
    float depth=fabricDepth(&armPanel);
    armPanel.sheet=vec(.00015f,0,depth-.001f);
    deep=pressFabric(&armPanel,skin,n,1);
    Vec relative=sub(sub(armPanel.sheet,deep),armPanel.shear);
    if(!(deep.x>0&&deep.z<0&&armPanel.shear.x>0&&fabricDepth(&armPanel)<depth&&
         relative.x>-.0000001f&&relative.x<.0000001f))return FALSE;
    // Sliding drags the skin less than sticking. Reverse the motion to
    // check that the restoring traction reverses with it.
    leg.sheet=vec(.008f,0,0);
    Garment fast=leg,reverse=leg;
    fast.speed2=tangentSpeed2(vec(.35f,0,0),n);
    leg.speed2=tangentSpeed2(vec(0,0,-.35f),n);
    reverse.sheet.x=-leg.sheet.x;
    pressFabric(&leg,skin,n,1);pressFabric(&fast,skin,n,1);pressFabric(&reverse,skin,n,1);
    if(!(leg.shear.x>fast.shear.x&&fast.shear.x>0&&reverse.shear.x==-leg.shear.x))return FALSE;
    // Saturate both compliance limits, then check the final clearance
    // for a crushed armPanel, a floating cuff and a loose coat.
    for(int j=0;j<8;j++){
        armPanel.sheet=vec(.02f,0,-.015f);
        pressFabric(&armPanel,skin,n,1);
    }
    if(!(armPanel.indent==.0032f&&armPanel.shear.x>.00159f&&armPanel.shear.x<.00161f))return FALSE;
    coat.sheet=cuff.sheet=vec(.025f,0,.04f);
    coat.fold=.005f;
    fitFabric(&armPanel,skin,n);fitFabric(&cuff,skin,n);fitFabric(&coat,skin,n);
    return armPanel.sheet.z>=fabricDepth(&armPanel)&&armPanel.sheet.z<.002f&&
           cuff.sheet.z<.004f&&cuff.sheet.x<.007f&&coat.sheet.z>.010f&&coat.sheet.z<.014f;
}
static BOOL coupledTests(DropMap *m){
    if(!fabricTests())return FALSE;
    static Vec control[SHELL_NODES];
    int maxSites=0;
    float response=0,low=1,high=1,worst=0,indent=0,shear2=0;
    m->scene.cue.rise=1;
    for(int d=0;d<4;d++)for(int tick=0;tick<=1680;tick+=60){
        m->scene.cue.direction=d;
        m->sample=dropAt(&m->scene,tick);
        m->count=0;
        for(int k=0;k<D_COUNT;k++)if(m->sample->pad[k].skin>.00001f){
            m->active[m->count++]=k;
            solveGel(m->gel+k,m->sample->pad+k);
        }
        if(!d){
            build(&surface,m,.1f);
            BodySolid *s=driveVolume(&surface,m);
            dress(&surface,m,s,0,NULL);
            for(int j=0;j<surface.nodes;j++)control[j]=readSolid(s,surface.binding+j);
        }
        build(&surface,m,.1f);
        BodySolid *s=driveVolume(&surface,m);
        SolidStats a;
        dress(&surface,m,s,1,&a);
        if(a.contacts>maxSites)maxSites=a.contacts;
        if(a.indent>indent)indent=a.indent;
        if(a.minJ<low)low=a.minJ;
        if(a.maxJ>high)high=a.maxJ;
        if(a.volumeError>worst)worst=a.volumeError;
        if(!(a.volumeError<.01f&&a.minJ>.5f&&a.maxJ<1.5f&&a.excursion<.05f&&a.slip<=.013001f))return FALSE;
        for(int j=0;j<surface.nodes;j++){
            Vec p=surface.p[j];
            if(!(p.z>=0&&dot(p,p)<80))return FALSE;
            const Garment *g=surface.cloth+j;
            float drag=dot(g->shear,g->shear);
            if(!(drag<=.001601f*.001601f&&g->indent<=.0032f))return FALSE;
            if(drag>shear2)shear2=drag;
            if(!d){
                Vec u=sub(control[j],readSolid(s,surface.binding+j));
                if(dot(u,u)>response)response=dot(u,u);
            }
        }
        if(!d&&tick==1020){
            U32 hash=digest(surface.p,surface.nodes*sizeof(Vec));
            measureEnvelope(m,.1f);
            if(digest(surface.p,surface.nodes*sizeof(Vec))!=hash)return FALSE;
        }
    }
    WCHAR msg[210];
    wsprintfW(msg,L"Cloth: peak %d sites, indent %d um, deep A/B %d um, volume ratio %d..%d permille, error %d ppm, shear %d um\r\n",
        maxSites,(int)(1.e6f*indent),(int)(1.e6f*root(response)),(int)(1000*low),(int)(1000*high),(int)(1.e6f*worst),
        (int)(1.e6f*root(shear2)));
    logLine(msg);
    return maxSites>20&&indent>.0001f&&response>1.e-9f&&shear2>1.e-10f;
}
// Sweep both upper arms from rest past horizontal. Check the actual
// cut mesh before material relaxation can hide a folded-back axilla.
static BOOL shoulderTests(Envelope *e,DropMap *m){
    DropSample *f=&m->snapshot;
    *f=*dropAt(&m->scene,0);
    m->sample=f;
    Vec last[2]={0};
    float minDrop=1,maxStep=0;
    for(int j=0;j<=36;j++){
        float a=(10+4*j)*DEG;
        for(int k=0;k<2;k++){
            Vec direction=rotateAxes(&f->torso,vec((k?.8f:-.8f)*sine(a),.6f*sine(a),-cosine(a)));
            Vec p=f->pos[D_SHOULDER+k];
            f->pos[D_ELBOW+k]=add(p,mul(direction,.307f));
            f->pos[D_WRIST+k]=add(p,mul(direction,.574f));
            f->pos[D_HAND+k]=add(p,mul(direction,.679f));
        }
        build(e,m,.1f);
        for(int k=0;k<2;k++){
            int first=0;
            while(first<e->nodes&&e->cloth[first].panel!=4+k)first++;
            if(first+2*LIMB>e->nodes)return FALSE;
            Vec crown=e->p[first+LIMB+6];
            if(!j){
                Vec pit=e->p[e->torso[PIT][k?0:16]];
                float drop=dot(sub(pit,e->p[first+18]),f->torso.up);
                if(!(drop>.002f&&drop<.04f))return FALSE;
                if(drop<minDrop)minDrop=drop;
            }else{
                Vec delta=sub(crown,last[k]);
                float step=root(dot(delta,delta));
                if(!(step<.018f))return FALSE;
                if(step>maxStep)maxStep=step;
            }
            last[k]=crown;
        }
    }
    // Change only muscle drive and verify local response on the loaded
    // side without moving the other sleeve.
    f->field.bank[1].path[LONG_TRICEPS].belly=1;
    build(e,m,.1f);
    float lift=0;
    for(int k=0;k<2;k++){
        int first=0;
        while(first<e->nodes&&e->cloth[first].panel!=4+k)first++;
        if(first+2*LIMB>e->nodes)return FALSE;
        Vec delta=sub(e->p[first+LIMB+6],last[k]);
        if(!k&&dot(delta,delta)>1.e-12f)return FALSE;
        if(k)lift=root(dot(delta,delta));
    }
    WCHAR line[148];
    wsprintfW(line,L"Sleeve: pit descent %d um, crown step %d um per 4 deg, loaded shift %d um\r\n",
        (int)(1.e6f*minDrop),(int)(1.e6f*maxStep),(int)(1.e6f*lift));
    logLine(line);
    return lift>.0001f;
}
BOOL envelopeTests(void){
    static Envelope e;
    static DropMap m;
    memset(&m.scene,0,sizeof m.scene);
    m.scene.height=1;m.scene.width=.96f;m.scene.friction=.71f;m.scene.cue=(DropCue){0,3};
    if(!shoulderTests(&e,&m))return FALSE;
    for(int d=0;d<4;d++){
        m.scene.cue.direction=d;
        for(int i=0;i<=DROP_SECONDS*DROP_HZ;i+=10){
            m.sample=dropAt(&m.scene,i);
            build(&e,&m,.5f);
            if(!i&&(!topology(e.nodes,e.faces,e.face)||!refine(&dense,&e)||
                     !topology(dense.nodes,dense.faces,dense.face)))return FALSE;
            if(i%80==0){
                for(int j=0;j<e.nodes;j++){
                    Binding *b=e.binding+j;
                    float sum=0;
                    for(int l=0;l<4;l++){
                        if(!(b->weight[l]>=0&&b->weight[l]<=1))return FALSE;
                        sum+=b->weight[l];
                    }
                    if(sum<.99999f||sum>1.00001f)return FALSE;
                }
                BodySolid *solid=driveVolume(&e,&m);
                SolidStats stats=measureSolid(solid);
                if(!(stats.minJ>.6f&&stats.maxJ<1.4f&&stats.volumeError<.01f))return FALSE;
            }
            for(int j=0;j<e.faces;j++){
                Patch t=e.face[j];Vec p=e.p[t.a];
                Vec u=sub(e.p[t.b],p),v=sub(e.p[t.c],p);
                Vec n=cross(u,v);
                if(!(dot(n,n)>1.e-19f&&dot(u,u)<.16f&&dot(v,v)<.16f))return FALSE;
            }
        }
    }
    WCHAR msg[112];
    wsprintfW(msg,L"Closed envelope: %d vertices, %d opposite edge pairs, %d triangles\r\n",
        e.nodes,3*e.faces/2,e.faces);
    logLine(msg);
    return coupledTests(&m);
}
