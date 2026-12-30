#include "oral.h"

// FacePoint stores rest space in mm and posed space in metres. Use the
// original tangents for each sample, never a neighbour already corrected.
static float smooth(float v){
    v=clamp(v,0,1);
    return v*v*(3-2*v);
}
static float pad(float x,float z,float w,float h){
    return smooth(1-x*x/(w*w)-z*z/(h*h));
}
// The fascia transmits most of the shortening tangentially. Measure the
// fibre in 3-D, then attenuate its normal component at the skin so that
// a deep attachment cannot drag the corner through the dental arch.
static FaceLine fibre(Vec origin,Vec insert,float radius,float effort,float strain,float limit){
    Vec path=sub(origin,insert);
    float length=root(dot(path,path));
    float travel=effort*clamp(length*strain,0,limit);
    return (FaceLine){origin,insert,unit(path),length,travel,radius,travel};
}
// The three corner fibres end in a shared modiolus. Solve its excursion
// against the surrounding lip ring. A loaded antagonist can carry tension
// while lengthening, so keep force and actual shortening separate.
static void coupleCorner(FaceLine *line,const float rest[3],float seal){
    Vec shift={0};
    for(int step=0;step<6;step++){
        Vec sum={0};
        for(int i=0;i<3;i++){
            FaceLine *f=line+i;
            if(rest[i]<1||f->length<1)continue;
            Vec path=sub(sub(f->origin,f->insertion),shift);
            float length=root(dot(path,path));
            float extension=length-rest[i];
            float recruited=clamp(f->travel/(rest[i]*.10f),0,1);
            float stress=f->travel+(.17f+.25f*recruited)*extension;
            float tension=clamp(stress,0,7);
            if(step==5){
                f->pull=tension;
                f->travel=clamp(-extension,-.22f*f->length,.22f*f->length);
            }
            sum=add(sum,mul(unit(path),tension));
        }
        // The modiolus slides tangentially. Most of the inward force
        // loads the dental support rather than translating the skin.
        sum.y*=.18f;
        shift=mixV(shift,mul(sum,1/(.78f+.62f*seal)),.55f);
    }
    for(int i=0;i<3;i++)line[i].pull/=.78f+.62f*seal;
}
// Let the superficial pad slide in the actor's own tangent plane.
// Reduce motion through the bone more strongly than motion away from it.
static Vec slidePad(Vec recoil,Vec normal,float depth){
    float along=dot(recoil,normal);
    Vec travel=sub(recoil,mul(normal,along*(along<0?.81f:.59f)));
    return mul(travel,clamp(.44f+.095f*depth,.61f,1.09f));
}
void attachLines(FaceSide *s,Vec corner,Vec lip,Vec maxilla,const Expression *e){
    float k=corner.x>0?1.f:-1.f;
    const Muscles *m=e->muscle+(corner.x>0);
    Vec zygoma=add(s->malar,vec(6*k,4,-4));
    Vec angle=e->jaw>0?mul(jawPoint(e,mul(s->angle,.001f)),1000):s->angle;
    Vec fascia=mixV(angle,s->malar,.35f);
    fascia.x+=8*k;fascia.y+=13;
    Vec base=add(s->angle,vec(-7*k,19,-6));
    Vec restFascia=add(mixV(s->angle,s->malar,.35f),vec(8*k,13,0));
    Vec spanW=sub(restFascia,corner),spanD=sub(base,corner);
    if(e->jaw>0)base=mul(jawPoint(e,mul(base,.001f)),1000);
    s->line[SMILE_LINE]=fibre(zygoma,corner,17,m->zygomatic,.118f,5.7f);
    s->line[WIDEN_LINE]=fibre(fascia,corner,14,m->risorius,.082f,3.9f);
    s->line[LOWER_LINE]=fibre(base,corner,14,m->depressor,.103f,5.6f);
    s->line[LIFT_LINE]=fibre(maxilla,lip,11,m->levator,.059f,2.24f);
    float rest[]={s->line[SMILE_LINE].length,root(dot(spanW,spanW)),root(dot(spanD,spanD))};
    coupleCorner(s->line,rest,m->lipRing);
    // The alar slip runs medial to the upper-lip elevator. Derive both
    // ends from the same maxillary measurement used by the bony shell.
    Vec bridge=add(maxilla,vec(-5*k,-3,clamp(.43f*(s->orbit.z-maxilla.z),5,15)));
    Vec wing=add(maxilla,vec(-2*k,8,-16));
    float lift=clamp(.76f*m->levator+.29f*e->flare,0,1);
    s->line[ALAR_LINE]=fibre(bridge,wing,10,lift,.068f,1.75f);
    // Fit the sliding plane to this side of the actor, once per pose.
    // The bony support limits inward recoil more than tangential slip.
    Vec span=sub(s->temple,s->orbit);
    Vec n=unit(vec(-k*span.y,k*span.x,0));
    Vec lag=mul(e->cheekLag,1000);
    float depth=dot(lag,n);
    s->padNormal=n;
    // Separate inward loading from translation. The displaced tissue
    // flows around the loaded core below, once per impulse.
    s->compression=clamp(-.32f*depth,0,1);
    s->drift=sub(lag,mul(n,depth*(depth<0?1.f:.38f)));
    // The lower pad follows a fraction of the moving jaw. Speech
    // supplies delayed load, but a gasp can open the jaw without a
    // spoken line. Avoid lifting the cheek in opposition to that motion.
    Vec mandible=mixV(s->angle,s->lowPad,.4f);
    Vec jaw=e->jaw>0?sub(mul(jawPoint(e,mul(mandible,.001f)),1000),mandible):vec(0,0,0);
    float open=e->jaw*(1-e->press);
    float draw=open*clamp(.45f+.42f*e->flare+.28f*e->exertion,0,1);
    float squeeze=m->cheek+.12f*m->orbital;
    s->highFlow=vec(-k*.34f*squeeze,1.50f*squeeze-.37f*e->cheekLoad,
        2.38f*squeeze-.34f*m->depressor);
    s->lowFlow=vec(k*(.64f*m->cheek-.72f*m->lipRing-.47f*draw),
        .59f*m->cheek-.72f*e->cheekLoad-.69f*draw,
        .75f*m->cheek-.38f*e->cheekLoad);
    s->lowFlow=add(s->lowFlow,mul(jaw,.21f));
    // The lower plane turns with the mandible. Thick compartments slide
    // farther than taut skin over the upper zygomatic attachment.
    Vec rim=unit(add(mul(n,2),unit(sub(s->highPad,s->malar))));
    Vec ramus=unit(add(mul(n,2),unit(sub(s->lowPad,angle))));
    s->highFlow=add(s->highFlow,slidePad(e->upperRecoil,rim,s->highDepth));
    s->lowFlow=add(s->lowFlow,slidePad(e->lowerRecoil,ramus,s->lowDepth));
}
static float padWeight(Vec q,Vec centre,float w,float h){
    return pad(q.x-centre.x,q.z-centre.z,w,h)*smooth((q.y-centre.y+32)/24);
}
float fatDepth(const FaceSide *s,Vec q){
    return s->highDepth*padWeight(q,s->highPad,25,24)
        +s->lowDepth*padWeight(q,s->lowPad,21,26);
}
Vec musclePull(const FaceSide *s,Vec q){
    Vec motion={0};
    for(int j=0;j<FACE_LINES;j++){
        const FaceLine *f=s->line+j;
        if((!f->pull&&!f->travel)||f->length<.01f)continue;
        Vec delta=sub(q,f->insertion);
        float along=dot(delta,f->axis);
        float u=along/(along>0?clamp(.97f*f->length,16,45):1.2f*f->radius);
        Vec normal=sub(delta,mul(f->axis,along));
        float distance=normal.x*normal.x+.17f*normal.y*normal.y+normal.z*normal.z;
        float w=smooth(1-u*u-distance/(f->radius*f->radius));
        float t=clamp(along/f->length,0,1);
        // A shortening fibre thickens at the belly, not at either tendon.
        float stretch=1-f->travel/f->length;
        float bulge=(1/root(stretch)-1)*f->radius*4*t*(1-t);
        Vec v=mul(f->axis,f->pull);
        v.y*=.18f;
        // Across the cheek, superficial tissue slips progressively over
        // the contracting belly. Its expansion follows the local normal.
        float cover=smooth(t*2)*smooth((1-t)*2);
        if(j<=LOWER_LINE){
            Vec n=unit(add(vec(0,1,0),mul(s->padNormal,cover)));
            float grip=clamp(.24f+.044f*s->lowDepth,.24f,.62f);
            v=add(mul(v,1-grip*cover),mul(n,bulge));
        }else v.y+=bulge;
        motion=add(motion,mul(v,w));
    }
    return motion;
}
// Unit indentation in the fitted cheek plane. For squared elliptical
// radius t, the normal profile integrates to zero over the footprint.
// The in-plane divergence cancels its through-thickness strain to
// first order. Both modes taper to zero with zero slope at the edge.
static Vec pressureField(Vec delta,Vec normal,float width,float height,float depth){
    Vec r=sub(delta,mul(normal,dot(delta,normal)));
    float t=(r.x*r.x+r.y*r.y)/(width*width)+r.z*r.z/(height*height);
    if(t>=1)return vec(0,0,0);
    float a=1-t;
    float axial=a*a*(1+2*t)*((10.f/3)*t-1);
    float slide=.5f*a*a*a*(1+(4.f/3)*t)/depth;
    return add(mul(normal,axial),mul(r,slide));
}
// Use the measured compartments for both expression and inertial
// transport. Their overlap must not count the same impulse twice.
static Vec transport(const FaceSide *s,Vec q,const Features *f,float recoil,BOOL support){
    float lip=q.z-f->lipZ,x=q.x>0?q.x:-q.x;
    if(x>72||q.y<=21||q.z>=f->eyeZ-14||q.z<=2)return vec(0,0,0);
    float range=smooth((f->eyeZ-q.z-14)/16)*smooth((q.z-2)/14);
    // Keep both halves of the split lip ring pinned at the mouth,
    // but do not cut a stationary horizontal stripe across the jaw.
    float split=smooth((lip*lip-1)/49);
    float slip=range*smooth((q.y-21)/18)*smooth(x/13)*(split+(1-split)*smooth((x-f->mouth-5)/14));
    slip*=1-pad(x,lip,f->mouth+5.f,14);
    float high=padWeight(q,s->highPad,28,26)*s->highDepth*.20f;
    float low=padWeight(q,s->lowPad,22,26)*s->lowDepth*.25f;
    float load=.85f*high+.67f*low;
    float mobile=slip*smooth((x-11)/14)*smooth((72-x)/9)*recoil;
    // Deep fascia travels with the pad, follows only part of muscle
    // excursion and stays against bone under normal pressure.
    Vec flow=mul(add(mul(s->highFlow,high),mul(s->lowFlow,low)),slip*(support?.46f:1));
    if(!support&&s->compression>0&&mobile>0){
        Vec a=sub(q,s->highPad),b=sub(q,s->lowPad);
        Vec upper=pressureField(a,s->padNormal,28,26,2.7f+s->highDepth);
        Vec lower=pressureField(b,s->padNormal,22,26,2.7f+s->lowDepth);
        float wa=.85f*.20f*s->highDepth*smooth((a.y+32)/24);
        float wb=.67f*.25f*s->lowDepth*smooth((b.y+32)/24);
        Vec pressure=add(mul(upper,wa),mul(lower,wb));
        flow=add(flow,mul(pressure,s->compression*mobile/(load>1?load:1)));
    }
    return add(flow,mul(s->drift,mobile*clamp(load,0,1)));
}
Vec movePad(const FacialFrame *face,Vec q,const Features *f,const Expression *e){
    const FaceSide *s=face->side+(q.x>0);
    return transport(s,q,f,1-.17f*e->press,FALSE);
}
// For a small patch, A0*h0 = A1*h1. The support under the patch follows
// the mandible at the chin and the cranium at the cheekbone. A limited
// step towards h1 leaves room for the actual muscle to move beneath it.
static Vec restore(Vec restU,Vec restV,Vec u,Vec v,Vec displacement,float thickness){
    Vec n0=cross(restV,restU),n1=cross(v,u);
    float a=dot(n0,n0),b=dot(n1,n1);
    if(a<.000001f||b<.000001f||dot(n0,n1)<=0)return vec(0,0,0);
    Vec normal=mul(n1,1/root(b));
    float target=thickness*clamp(root(a/b)-1,-.24f,.24f);
    float depth=dot(displacement,normal);
    float delta=target-depth;
    // Limit the correction continuously at extreme expressions.
    return mul(normal,delta/root(1+delta*delta*.55f));
}
void conserveCheek(FacePoint *dst,const FacePoint *ring,const FacePoint *lo,
    const FacePoint *hi,int sides,const Features *f,const Expression *e,const FacialFrame *face){
    memcpy(dst,ring,(sides+1)*sizeof *dst);
    // Lower rows turn under the jaw towards the nape. The back of
    // the skull no longer defines the height of the facial samples.
    if(lo==ring||hi==ring||ring[sides/2].neutral.z>=f->eyeZ-14)return;
    for(int i=1;i<sides;i++){
        Vec q=ring[i].neutral;
        float x=q.x<0?-q.x:q.x;
        if(q.y<21||x>64||q.z<=2||q.z>=f->eyeZ-14)continue;
        float z=q.z,lip=z-f->lipZ;
        float range=smooth((f->eyeZ-z-14)/16)*smooth((z-2)/14);
        const FaceSide *s=face->side+(q.x>0);
        float cheek=padWeight(q,s->highPad,30,33);
        float lower=padWeight(q,s->lowPad,27,34);
        float chin=pad(x,z-face->chin.z,29,16);
        float mask=clamp(cheek+lower+chin,0,1)*range*smooth((q.y-21)/18);
        // The two split rings must keep identical commissures. Fade
        // well before either edge, including the one-sided derivatives.
        mask*=smooth((lip*lip-4)/80);
        mask*=1-pad(x,lip,f->mouth+11.f,17);
        // Keep the nasal support fixed without pinning the chin.
        mask*=1-smooth((lip-6)/14)*(1-smooth((x-9)/10));
        float rim=0;
        if(x<f->mouth&&lip>-14&&lip<14){
            // Anchor at the split, then distribute compression over the
            // measured red lip. The lower pad is deeper than the upper.
            float h=clamp(f->lip*.5f,4.2f,8);
            float distance=lip<0?-lip:lip;
            rim=smooth(distance/(.40f*h))*smooth((1.46f-distance/h)/.86f)
                *smooth((f->mouth-x)/10)*smooth((q.y-32)/15);
        }
        if(mask<=0&&rim<=0)continue;
        Vec du=sub(ring[i+1].neutral,ring[i-1].neutral);
        Vec dv=sub(hi[i].neutral,lo[i].neutral);
        Vec u=mul(sub(ring[i+1].posed,ring[i-1].posed),1000);
        Vec v=mul(sub(hi[i].posed,lo[i].posed),1000);
        if(rim>0){
            // Follow the rotating bed, including its translation. Its
            // area change alone determines the passive thickness term.
            float thickness=clamp(f->lip*(lip<0?.34f:.27f),2,5);
            Vec delta=restore(du,dv,u,v,vec(0,0,0),thickness);
            dst[i].posed=add(ring[i].posed,mul(delta,.00065f*rim));
            if(mask<=0)continue;
            mask*=1-rim;
        }
        Vec rest=mul(q,.001f);
        float jaw=smooth((-lip-2)/21);
        Vec support=mixV(rest,jawPoint(e,rest),jaw);
        Vec shift=mul(sub(ring[i].posed,support),1000);
        // Translation of the fat pad is not a change of thickness.
        // Keep its spatial gradient in the area term, but measure the
        // normal displacement relative to the travelling compartment.
        Vec base=transport(s,q,f,1-.17f*e->press,TRUE);
        shift=sub(shift,mul(base,smooth((q.y-18)*.042f)));
        float thickness=2.7f+fatDepth(s,q);
        Vec delta=restore(du,dv,u,v,shift,thickness);
        dst[i].posed=add(dst[i].posed,mul(delta,.00068f*mask));
    }
}
// A compressed patch at the cheek must still thicken if the nape is
// resampled. A split lip edge must remain unmodified on either side.
static BOOL contourTest(void){
    Features f={.eyeZ=111,.lipZ=36,.mouth=24};
    FacialFrame face={0};
    Expression e={0};
    FacePoint ring[5]={0},lo[5]={0},hi[5]={0},out[5];
    face.side[1].highPad=vec(35,63,83);
    face.side[1].highDepth=5;
    for(int i=1;i<=3;i++){
        ring[i].neutral=vec(35.f+i-2,63,83);
        ring[i].posed=vec(.035f+.0009f*(i-2),.063f,.083f);
    }
    lo[2]=(FacePoint){vec(.035f,.063f,.082f),vec(35,63,82)};
    hi[2]=(FacePoint){vec(.035f,.063f,.084f),vec(35,63,84)};
    conserveCheek(out,ring,lo,hi,4,&f,&e,&face);
    float height=out[2].posed.y;
    if(height<.0632f||height>.064f)return FALSE;
    ring[0].neutral.z=114;
    conserveCheek(out,ring,lo,hi,4,&f,&e,&face);
    if(out[2].posed.y!=height)return FALSE;
    conserveCheek(out,ring,ring,hi,4,&f,&e,&face);
    if(out[2].posed.y!=ring[2].posed.y)return FALSE;
    conserveCheek(out,ring,lo,ring,4,&f,&e,&face);
    return out[2].posed.y==ring[2].posed.y;
}
// Stretch or compress the moving bed by 16 percent, with translation
// and a rigid rotation. Measure the column along the rotated normal.
static BOOL lipStrainTest(void){
    Features f={.eyeZ=111,.lipZ=36,.mouth=24,.lip=12};
    FacialFrame face={0};
    Expression e={0};
    Vec at=vec(.003f,.073f,.036f),t=vec(.8f,.6f,0),n=vec(-.6f,.8f,0);
    FacePoint ring[5]={0},lo[5]={0},hi[5]={0},out[5];
    for(int side=-1;side<=1;side+=2){
        float z=36+3.f*side;
        float depth=side<0?4.08f:3.24f;
        lo[2]=(FacePoint){sub(at,vec(0,0,.001f)),vec(0,70,z-1)};
        hi[2]=(FacePoint){add(at,vec(0,0,.001f)),vec(0,70,z+1)};
        for(int k=-1;k<=1;k++){
            float scale=1+.16f*k;
            for(int j=-1;j<=1;j++){
                ring[2+j]=(FacePoint){add(at,mul(t,.001f*scale*j)),vec((float)j,70,z)};
            }
            conserveCheek(out,ring,lo,hi,4,&f,&e,&face);
            Vec delta=mul(sub(out[2].posed,at),1000);
            float error=scale*(depth+dot(delta,n))-depth;
            if(dot(delta,delta)>.63f||dot(delta,t)*dot(delta,t)>1.e-8f)return FALSE;
            if(!k){if(dot(delta,delta)>1.e-8f)return FALSE;}
            else if(error*error>.0064f*depth*depth)return FALSE;
            conserveCheek(out,ring,side<0?lo:ring,side<0?ring:hi,4,&f,&e,&face);
            if(dot(sub(out[2].posed,at),n))return FALSE;
        }
    }
    return TRUE;
}
// Sample equal-area annuli on an oblique patch. Measure the actual
// deformed three-dimensional column with central differences, before
// the surface correction or anatomical masks can hide a volume error.
static BOOL pressureTest(void){
    Vec n=vec(.6f,.8f,0),u=vec(.8f,-.6f,0),v=vec(0,0,1);
    float net=0,worst=0;
    for(int i=0;i<64;i++){
        float radius=root((i+.5f)/64);
        Vec p=add(mul(u,.6f*22*radius),mul(v,.8f*26*radius));
        Vec d=pressureField(p,n,22,26,6);
        float axial=dot(d,n);
        if((i==0&&axial>-.9f)||(i==32&&axial<.25f)||dot(d,p)<0)return FALSE;
        net+=axial;
        Vec du=mul(u,.05f),dv=mul(v,.05f);
        Vec dx=sub(pressureField(add(p,du),n,22,26,6),pressureField(sub(p,du),n,22,26,6));
        Vec dz=sub(pressureField(add(p,dv),n,22,26,6),pressureField(sub(p,dv),n,22,26,6));
        // 0.6 mm load over a 6 mm layer, sampled 0.1 mm apart.
        Vec area=cross(add(v,mul(dz,6)),add(u,mul(dx,6)));
        float ratio=dot(area,add(n,mul(d,.1f)));
        if(!(ratio>.99f&&ratio<1.01f))return FALSE;
        float error=ratio>1?ratio-1:1-ratio;
        if(error>worst)worst=error;
    }
    Vec outside=pressureField(mul(u,23),n,22,26,6);
    if(dot(outside,outside)||net<-.064f||net>.064f)return FALSE;
    WCHAR line[128];
    wsprintfW(line,L"Cheek pressure: 64 annuli, peak column volume error %d ppm at 600 um load\r\n",
        (int)(worst*1000000));
    logLine(line);
    return TRUE;
}
// Compare the same fibre recruitment under two levels of lip resistance.
// An antagonist stretched by the smile should gain tension while its
// cross section narrows. Mirror both sides of the same test head.
static BOOL cornerTest(void){
    Vec first={0};
    for(int k=-1;k<=1;k+=2){
        FaceSide s={0};
        s.angle=vec(k*46.f,16,25);s.malar=vec(k*40.f,53,85);
        s.temple=vec(k*56.f,20,89);s.orbit=vec(k*31.f,60,111);
        Vec corner=vec(k*24.f,70,36),lip=vec(k*12.f,77,42),base=vec(k*16.f,72,79);
        Expression e={0};
        Muscles *m=e.muscle+(k>0);
        m->zygomatic=1;m->levator=.76f;
        attachLines(&s,corner,lip,base,&e);
        Vec free=musclePull(&s,corner);
        Vec wing=musclePull(&s,s.line[ALAR_LINE].insertion);
        FaceLine down=s.line[LOWER_LINE];
        if(!(free.x*k>0&&free.z>2&&wing.z>.5f&&down.pull>0&&down.travel<0))return FALSE;
        m->lipRing=1;
        attachLines(&s,corner,lip,base,&e);
        Vec held=musclePull(&s,corner);
        if(!(held.z>0&&held.z<free.z-.4f))return FALSE;
        if(k<0)first=vec(-free.x,free.y,free.z);
        else{
            Vec d=sub(free,first);
            if(dot(d,d)>1.e-8f)return FALSE;
            WCHAR line[128];
            wsprintfW(line,L"Muscle: corner lift free / held %d / %d um, alar lift %d um\r\n",
                (int)(free.z*1000),(int)(held.z*1000),(int)(wing.z*1000));
            logLine(line);
        }
    }
    return TRUE;
}
BOOL tissueTest(void){
    if(!cornerTest())return FALSE;
    if(!contourTest()||!lipStrainTest()||!pressureTest()||!cheekVolumeTest())return FALSE;
    Vec u=vec(1,0,0),v=vec(0,0,1),zero=vec(0,0,0);
    Vec neutral=restore(u,v,u,v,zero,6);
    Vec rigid=restore(u,v,vec(.8f,.6f,0),v,zero,6);
    if(dot(neutral,neutral)||dot(rigid,rigid)>.000001f)return FALSE;
    for(int j=-3;j<=3;j++)if(j){
        float scale=1+.05f*j;
        Vec delta=restore(u,v,mul(u,scale),v,zero,6);
        float before=6*(scale-1),after=scale*(6+delta.y)-6;
        if(delta.y*j>=0||after*after>=before*before*.09f)return FALSE;
    }
    Vec bulge=restore(u,v,u,v,vec(0,2,0),6);
    Vec flat=restore(u,v,zero,v,zero,6);
    // A compressed column already expanded laterally to preserve volume
    // must not be corrected a second time.
    Vec balanced=restore(u,v,mul(u,1.2f),v,vec(0,-1,0),6);
    return bulge.y<-.5f&&bulge.y>-1.4f&&!dot(flat,flat)&&dot(balanced,balanced)<1.e-8f;
}
