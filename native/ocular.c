#include "mesh.h"
#include "life.h"

// All distances are in the neutral head frame in millimetres. The pupil
// guide is a search prior. A dark upper lash must not pull the centre of
// rotation up when the photographed eye is only partly open.
static float sq(float a){return a*a;}
static float mag(float a){return a<0?-a:a;}
static float ease(float a){a=clamp(a,0,1);return a*a*(3-2*a);}
static int luma(U32 c){return (int)(((c>>16)+2*((c>>8)&255)+(c&255))/4);}
static U32 frontal(const Makeup *m,float x,float h){
    const Projection *a=m->map;
    float u=a->u-x*m->eyeSpan;
    return readPortrait(a,u,a->v-h*a->scale+(u-a->u)*m->tilt);
}
// Locate the limbus in the same low-resolution samples that locate the
// pupil. Use opposing edges and three central rows to reject lashes and
// single glints. A low-contrast or clipped iris keeps the geometric prior.
static float irisRadius(const int sample[11][21],float prior){
    float radius[2]={0},confidence=1;
    for(int k=0;k<2;k++){
        int sign=k?1:-1;
        float peak=0,local=0,total=0;
        for(int i=4;i<=8;i++){
            int a=10+(i-1)*sign,b=10+(i+1)*sign;
            float contrast=(sample[4][b]-sample[4][a]+2*(sample[5][b]-sample[5][a])+
                sample[6][b]-sample[6][a])*.25f;
            float w=sq(clamp(contrast-12,0,115));
            local+=i*w;total+=w;
            if(contrast>peak)peak=contrast;
        }
        if(total<=0)return prior;
        radius[k]=local/total;
        confidence*=ease((peak-14)/30);
    }
    confidence*=ease((2.4f-mag(radius[0]-radius[1]))/1.6f);
    float observed=clamp(.5f*(radius[0]+radius[1]),5.1f,6.25f);
    return prior+.64f*confidence*(observed-prior);
}
// Where visible, the white on either side of the iris has less red
// excess than the surrounding skin. A dark eyelash can also be neutral,
// so require both brightness and a colour difference. Three columns
// suppress a single highlight. All measurements use the fixed guide LOD.
static int warmth(U32 c){return (int)((c>>16)&255)-(int)(c&255);}
static float lidEdge(const float *band,int step,float peak,float predicted){
    float sum=0,mass=0,strongest=0;
    for(int i=1;i<=7;i++){
        float in=band[(i-1)*step],out=band[(i+1)*step];
        float slope=clamp(in-out,0,42);
        float w=sq(slope)*ease(in/peak);
        sum+=i*w;mass+=w;
        if(slope>strongest)strongest=slope;
    }
    if(!mass)return 0;
    float confidence=ease((peak-8)/19)*ease((strongest-6)/15);
    return confidence*clamp(step*sum/mass-predicted,-1.25f,1.25f);
}
static void fitMargins(const Projection *p,const Makeup *m,Iris *eye,int side){
    float sign=(eye->x<0?-1.f:1.f)*(side?1.f:-1.f);
    float band[17]={0};
    for(int i=-1;i<=1;i++){
        float u=p->u-(eye->x+sign*(7.6f+i))*m->eyeSpan;
        float v=p->v+(u-p->u)*m->tilt;
        float ref=.5f*(warmth(readPortrait(p,u,v-8*p->scale))+
                       warmth(readPortrait(p,u,v+8*p->scale)));
        for(int j=-8;j<=8;j++){
            U32 c=readPortrait(p,u,v-j*p->scale);
            float bright=clamp(.75f*(luma(c)-39),0,42);
            band[j+8]+=clamp(ref-warmth(c),0,bright)/3;
        }
    }
    float peak=0;
    for(int i=6;i<=10;i++)if(band[i]>peak)peak=band[i];
    if(peak<=8)return;
    // The columns straddle t = +/- 0.5 in margins(). Compare with the
    // neutral arch, before muscle, gaze or blink displaces the plates.
    float t=side?.5f:-.5f,center=eye->z+1.05f*t-.25f;
    float arc=m->aperture*(.61f*.75f+.39f*root(.75f));
    float cover=clamp(.93f*m->aperture-eye->radius+.74f,0,.97f);
    float upper=center+arc*(.93f-.13f*t)-.75f*cover*ease(1-sq(7.6f/12));
    float lower=center-arc*(.76f+.08f*t);
    eye->upperFit[side]=lidEdge(band+8,1,peak,upper);
    eye->lowerFit[side]=lidEdge(band+8,-1,peak,lower);
}
// Estimate the residual of the studio shadow *once* from the immutable
// portrait. Compare several columns along the orbital rim to the cheek
// below it. A lash, a freckle or hair should not steer the whole band.
static void fitPad(const Projection *p,const Makeup *m,Iris *eye){
    for(int row=0;row<5;row++)for(int k=0;k<5;k++){
        float w=0,sum=0;
        for(int i=-1;i<=1;i++){
            float u=p->u-(eye->x+6*(k-2)+i*2.4f)*m->eyeSpan;
            float v=p->v+(u-p->u)*m->tilt;
            for(int j=0;j<3;j++){
                U32 a=readPortrait(p,u,v+(6+2*row+j)*p->scale);
                U32 b=readPortrait(p,u,v+(18+j)*p->scale);
                int pad=luma(a),cheek=luma(b);
                if(cheek<38||cheek>232||pad<.54f*cheek||warmth(a)<6||warmth(b)<6)continue;
                float trust=ease(1.32f-sq((warmth(a)-warmth(b))/37.f));
                float delta=(float)(cheek-pad);
                delta-=clamp(delta,-3,3);
                sum+=trust*clamp(delta/(pad+6.f),-.18f,.38f);
                w+=trust;
            }
        }
        eye->padGain[row][k]=ease(w/6)*clamp(.78f*sum/(w+.8f),-.085f,.19f);
    }
}
// Correct both banks of the photographed fold. A single exposure per
// column brightens the bright bank as well, retaining the baked roll.
static float padExposure(const Iris *eye,float x,float depth){
    float col=clamp(2+(x-eye->x)/6,0,4);
    float row=clamp((depth-7)*.5f,0,4);
    int i=minI((int)col,3),j=minI((int)row,3);
    const float *a=eye->padGain[j]+i;
    const float *b=eye->padGain[j+1]+i;
    float u=ease(col-i),v=ease(row-j);
    float lo=a[0]+u*(a[1]-a[0]),hi=b[0]+u*(b[1]-b[0]);
    return lo+v*(hi-lo);
}
static Iris locate(const Makeup *m,int sign){
    Iris eye={0};
    float x0=sign*m->eyeCenter;
    int light=0,dark=255;
    // Always use the same resolution to locate the pupils. A switch to
    // the original texture for a close-up cannot change the socket shape.
    Projection p=m->map[0];p.pixels=m->hairGuide;p.side=PHOTO_SIDE;
    if(!p.pixels)return eye;
    float u=p.u-x0*m->eyeSpan,v=p.v+(u-p.u)*m->tilt;
    int samples[11][21];
    for(int j=-5;j<=5;j++)for(int i=-10;i<=10;i++){
        int y=luma(readPortrait(&p,u-i*m->eyeSpan,v-j*p.scale));
        samples[j+5][i+10]=y;
        light=maxI(light,y);dark=minI(dark,y);
    }
    if(light-dark<39)return eye;
    float mass=0,dx=0,dz=0,threshold=.57f*dark+.43f*light;
    for(int j=-5;j<=5;j++)for(int i=-10;i<=10;i++){
        float w=clamp(threshold-samples[j+5][i+10],0,128);
        w*=1-.55f*sq(j*.2f);
        mass+=w;dx+=i*w;dz+=j*w;
    }
    if(mass<110)return eye;
    eye.valid=TRUE;
    eye.x=x0+clamp(dx/mass,-2.9f,2.9f);
    eye.z=clamp(dz/mass-.32f,-2.5f,2.f);
    eye.radius=irisRadius(samples,clamp(.18f*m->eyeCenter,5.15f,6.2f));
    fitMargins(&p,m,&eye,0);
    fitMargins(&p,m,&eye,1);
    fitPad(&p,m,&eye);
    return eye;
}

static Vec localVector(const Makeup *m,Vec p){
    return vec(dot(m->inverse[0],p),dot(m->inverse[1],p),dot(m->inverse[2],p));
}
// The optical axis travels 10.9 mm to the iris. Sight lines share
// a fixation point, but retain the calibrated rest pose at infinity.
static float fixation(float gaze,float offset,float metres){
    if(!(metres>0))return gaze;
    float parallax=10.9f*offset/(1000*clamp(metres,.52f,10000));
    return clamp(gaze-clamp(parallax,-.64f,.64f),-4.2f,4.2f);
}
// Pick up the actor's iris hue without calibrating to a bright window
// in the source image. One specular outlier cannot move the median.
static U32 irisTone(const Makeup *m,float x,float z){
    U32 a=frontal(m,x-3.2f,z),b=frontal(m,x+3.2f,z),c=frontal(m,x,z-2.9f);
    if(luma(a)>luma(b)){U32 temp=a;a=b;b=temp;}
    U32 mid=luma(c)<luma(a)?a:luma(c)>luma(b)?b:c;
    return mixColor(mid,mixColor(a,b,128),48);
}
static U32 irisSample(const Iris *eye,U32 raw,float coverage){
    float excess=ease((luma(raw)-luma(eye->pigment)-27)/59.f);
    return mixColor(raw,eye->pigment,(int)(247*coverage*excess));
}
// A fixation has small interspersed shifts. Use the actor's own clock
// and a smooth return so a skipped frame or a camera cut has no effect.
static Vec driftAt(U32 seed,float time){
    float clock=time*1.87f;
    int slot=(int)clock;
    seed^=2654435761u*(U32)(slot+1);
    float age=clock-slot-.05f-.25f*random01(&seed);
    float reach=.035f+.105f*random01(&seed);
    float angle=2*PI*random01(&seed);
    float returnAt=.19f+.12f*random01(&seed);
    float envelope=ease(age/.085f)*ease((returnAt+.36f-age)/.36f);
    return mul(vec(cosine(angle),0,.65f*sine(angle)),reach*envelope);
}
// Compensate the uncommanded part of a head turn. Dialogue and deliberate
// nods already include eye compensation in expressionAt. During contact
// use a short arc on the physical head track instead of the actor's mark.
static float headArc(const LifeSample *track,int frame,int fps){
    int past=maxI(0,frame-maxI(1,(fps*70+500)/1000));
    if(past==frame)return 0;
    const LifeSample *a=track+past,*b=track+frame;
    if(!(a->falling||a->held)||!(b->falling||b->held))return 0;
    float delta=(b->heading-a->heading)*DEG;
    // Reject discontinuous teleports and wrap the +/-180 degree seam.
    float rate=.070f*fps/(frame-past);
    return sine(delta)*rate*ease((cosine(delta)-.77f)/.17f);
}
// An unaddressed turn has no partner for expressionAt to follow. Start
// both eyes before the shoulder turn, then track the remaining bearing
// in the head frame. Release as the head arrives. No camera dependence.
static float turnLead(float angle,float remaining,float age){
    if(age<=-.126f)return 0;
    angle*=DEG;
    remaining*=DEG;
    float reach=sine(remaining);
    // Suppress ambiguous reversals, tiny corrective turns and cuts.
    float weight=ease((cosine(angle)+.52f)/.54f)*ease(mag(sine(angle))/.14f);
    float stroke=ease((age+.126f)/.114f);
    return -stroke*weight*2.47f*reach/root(.068f+reach*reach);
}
// The fixed-camera hair take and hand-keyed actor turns have no beat.
// Look only a short way along the active segment. Never anticipate a
// held key, jump cut, walk or an unfinished lateral translation.
static float keyLead(const Object *o,int frame,int fps){
    if(o->walk)return 0;
    for(int i=1;i<o->count;i++){
        const Key *a=o->keys+i-1,*b=a+1;
        if(a->hold||b->frame<=frame||b->frame-a->frame<2)continue;
        float age=(float)(frame-a->frame)/fps;
        if(age<=-.126f)return 0;
        Vec delta=sub(b->pose.position,a->pose.position);
        if(dot(delta,delta)>.0025f)continue;
        float angle=b->pose.angle-a->pose.angle;
        if(angle>180)angle-=360;
        if(angle< -180)angle+=360;
        if(mag(angle)<.5f)continue;
        float seconds=(float)(b->frame-a->frame)/fps;
        float ahead=clamp(seconds-(age>0?age:0),0,.19f);
        return turnLead(angle,angle*ahead/seconds,age);
    }
    return 0;
}
static float orientEyes(const Project *p,int actor,int frame,const Expression *e){
    if(e->focusMeters>0)return 0;
    const Object *o=p->obj+actor;
    if(!p->drama.count)return keyLead(o,frame,p->fps);
    for(int i=0;i<p->drama.count;i++){
        const Beat *b=p->drama.beats+i;
        if(b->last<frame||b->actor!=o->id||b->action!=FACE_ACTOR||b->target)continue;
        if(2*(frame-b->first)>=b->last-b->first)continue;
        float age=(float)(frame-b->first)/p->fps;
        if(age<=-.126f)return 0;
        // The director can give an explicit turn target. Keep the
        // existing eye / neck tracking in charge of those cues.
        float heading=frame<b->first?b->from.angle:stagePose(p,o,frame,NULL).angle;
        return turnLead(b->to.angle-b->from.angle,b->to.angle-heading,age);
    }
    return 0;
}
static Vec stabilise(const Rig *r){
    const Project *p=r->timeline;
    if(!p||p->fps<=0||r->eyeFrame<0||r->eyeFrame>=p->frames||
        r->eyeActor<0||r->eyeActor>=p->count)return vec(0,0,0);
    const Expression *e=&r->expression;
    const LifeSample *track=lifeTrack(p,r->eyeActor);
    const LifeSample *now=track+r->eyeFrame;
    float time=(float)r->eyeFrame/p->fps;
    U64 id=r->makeup->frontId;
    Vec drift=driftAt((U32)id^(U32)(id>>32),time);
    float turn=e->restTurn,pitch=r->nodCos?r->nodSin-sine(e->pitch):0;
    if(now->falling||now->held){
        turn=headArc(track,r->eyeFrame,p->fps);
        pitch=now->nod;
    }else drift.x+=orientEyes(p,r->eyeActor,r->eyeFrame,e);
    float gain=(1-.76f*e->avert)*(1-.62f*now->flinch);
    float lock=clamp(.72f+.19f*now->bracing-.25f*e->startle,.32f,.95f);
    Vec offset=vec(clamp(turn,-.145f,.145f),0,-clamp(pitch,-.078f,.078f));
    return mul(add(mul(drift,1-.7f*now->alert),mul(offset,10.9f*lock)),gain);
}
// Consensual pupil response is shared between the two eyes. Lighting
// changes the pupil paint and refraction sampling, never the depth buffer.
static float pupilRadius(float key,float dark,float focus,float alarm){
    float convergence=focus>0?ease((1.65f-focus)/1.13f):0;
    return clamp(2.18f-.46f*clamp(key,0,1)+1.02f*dark-.31f*convergence+.32f*alarm,1.39f,3.4f);
}
// Integrate only the reopening stroke of a blink. Each newly exposed
// strip leaves a short-lived, smoother film. A bounded time window and
// fixed physical sampling interval keep seeks and frame-rate changes
// independent of the order in which the renderer visits the frames.
static float blinkFilm(float time,U32 id,int hair){
    float open=blinkAperture(time,id,hair),amount=0;
    for(int i=1;i<=32;i++){
        float previous=blinkAperture(time-i*.025f,id,hair);
        if(previous<open)amount+=(open-previous)*ease((33-i)/32.f);
        open=previous;
    }
    return clamp(amount,0,1);
}
void fitEyes(Rig *r,float opening){
    Makeup *m=r->makeup;
    // Invert the complete head transform, including asymmetric scaling.
    // The optical system uses local mm and stays fixed during camera cuts.
    Vec origin=world(r,vec(0,0,0));
    Vec x=sub(world(r,vec(1,0,0)),origin);
    Vec y=sub(world(r,vec(0,1,0)),origin);
    Vec z=sub(world(r,vec(0,0,1)),origin);
    float inv=1/dot(x,cross(y,z));
    m->inverse[0]=mul(cross(y,z),inv);
    m->inverse[1]=mul(cross(z,x),inv);
    m->inverse[2]=mul(cross(x,y),inv);
    m->camera=mul(localVector(m,sub(r->eye,origin)),1000);
    m->key=unit(localVector(m,r->light));
    // Measure foreshortening after head pitch, scale and the fall basis
    // have all been applied. The orbit lies in front of the head pivot.
    m->profile=unit(sub(m->camera,vec(0,70,m->eye))).y;
    m->halfY=unit(add(m->key,unit(sub(m->camera,vec(0,70,m->eye))))).y;
    m->opening=ease((opening-.20f)/.80f);
    m->aperture=clamp(r->features->lid*.6f,5,7);
    m->gazeX=r->expression.gazeX;m->gazeZ=r->expression.gazeZ;
    m->squint=r->expression.squint;
    const Expression *e=&r->expression;
    m->lipWidth=(float)r->features->mouth;
    m->lipMotion=ease(2.2f*e->jaw+.85f*mag(e->smile)+.8f*mag(e->spread)+
        .93f*e->round+.69f*e->press+.6f*e->purse);
    BOOL manual=r->preview&&(r->preview->aim||r->preview->x||r->preview->z);
    float focus=manual?0:r->expression.focusMeters;
    float lag=0;
    if(!manual){
        Vec offset=stabilise(r);
        m->gazeX=clamp(m->gazeX+offset.x,-3.8f,3.8f);
        m->gazeZ=clamp(m->gazeZ+offset.z,-2.9f,2.1f);
        lag=e->lidLag;
    }
    float dark=r->night?1.f:0.f;
    if(r->night&&r->timeline&&r->timeline->night>0&&r->timeline->fps>0)
        dark=ease(((float)(r->eyeFrame-r->timeline->night)/r->timeline->fps-.18f)/1.14f);
    float pupil=pupilRadius(m->key.y,dark,focus,e->startle);
    float refresh=0;
    const Project *p=r->timeline;
    if((!r->preview||r->preview->opening<0)&&p&&p->fps>0&&
        r->eyeActor>=0&&r->eyeActor<p->count&&r->eyeFrame>=0&&r->eyeFrame<p->frames)
        refresh=blinkFilm((float)r->eyeFrame/p->fps,(U32)m->frontId,p->obj[r->eyeActor].appearance);
    for(int side=0;side<2;side++){
        Iris *eye=m->iris+side;
        *eye=locate(m,side?1:-1);
        if(!eye->valid)continue;
        const Muscles *a=&r->expression.muscle[side];
        eye->squeeze=clamp(.72f*a->orbital+.27f*a->zygomatic+.17f*a->corrugator,-.7f,1);
        eye->lift=clamp(.41f*a->frontalis-.12f*a->corrugator+lag,-.85f,.96f);
        eye->pupil=pupil;
        eye->refresh=refresh;
        eye->aimX=fixation(m->gazeX,eye->x*r->scale.x,focus);
        eye->axis=unit(vec(eye->aimX,10.9f,m->gazeZ));
        eye->right=unit(cross(eye->axis,vec(0,0,1)));
        eye->up=cross(eye->right,eye->axis);
        eye->pigment=irisTone(m,eye->x,eye->z);
        eye->sclera=mixColor(frontal(m,eye->x-8,eye->z),frontal(m,eye->x+8,eye->z),128);
        Vec view=unit(sub(m->camera,vec(eye->x,73,m->eye+eye->z)));
        eye->oblique=ease(((side?-view.x:view.x)-.45f)/.44f);
        // Also fade the baked iris on the near eye as the projection
        // diverges from the frontal proof. Preserve the lash corners.
        eye->oblique+=(1-eye->oblique)*.74f*ease((mag(view.x)-.26f)/.56f);
        Vec half=unit(add(view,m->key));
        // A catchlight travels across the cornea with the light and
        // camera, independently of the iris and the painted skin.
        eye->glintX=5.38f*eye->axis.x+7.8f*half.x;
        eye->glintZ=5.38f*eye->axis.z+7.8f*half.z;
    }
    // Roll, pitch and the fall basis all change how far the brow
    // shields the wet surface. Use the same head frame as the ray.
    m->spark=ease((m->profile-.03f)*3)*ease((m->key.y+.25f)*2.5f);
}
typedef struct {float t,weight,meet,low,high;} Margins;
static Margins margins(const Makeup *m,const Iris *eye,float x){
    float t=(mag(x)-mag(eye->x))/15.2f;
    float q=clamp(1-t*t,0,1);
    float weight=ease((1.17f-mag(t))/.34f);
    float outer=ease((t-.24f)*1.56f);
    float close=1-m->opening;
    float corner=outer*(1.12f*eye->squeeze+.30f*close);
    float meet=eye->z-.35f+1.05f*t-2.43f*q+corner+.68f*eye->squeeze*q;
    float offset=eye->z+1.05f*t-.25f+corner;
    float arc=.61f*q+.39f*root(q);
    // The upper tarsus follows vertical gaze. Cheek contraction raises
    // the lower lid, especially at its lateral end. The medial canthus
    // remains attached to the nasal wall.
    float gaze=eye->aimX*(eye->x<0?-1.f:1.f);
    float upper=offset+m->aperture*arc*(.93f-.13f*t)*(1-.18f*m->squint);
    float lower=offset-m->aperture*arc*(.76f+.08f*t)*(1-.12f*m->squint);
    // Let the relaxed upper lid cover part of the calibrated limbus.
    // Follow the pupil slightly across the arch without moving either
    // canthus. Frontalis recruitment can still expose the upper iris.
    if(eye->radius>0){
        float cover=clamp(.93f*m->aperture-eye->radius+.74f,0,.97f);
        float arcCentre=(x-eye->x-.46f*eye->aimX)/12;
        upper-=q*cover*ease(1-sq(arcCentre));
    }
    // Blend across the pupil, taper to both tendons and retain a
    // minimum open gap even on a low-contrast, half-lidded portrait.
    float side=ease(.5f+t);
    float fit=.71f*q;
    upper+=fit*(eye->upperFit[0]+side*(eye->upperFit[1]-eye->upperFit[0]));
    lower+=fit*(eye->lowerFit[0]+side*(eye->lowerFit[1]-eye->lowerFit[0]));
    // The apex follows the iris before the lid reaches the canthus.
    // During closure the lower margin rises a little, then settles on
    // the seam. Orbicularis tightens the temporal half more strongly.
    float press=eye->squeeze*(1+.30f*t);
    upper+=q*(.57f*m->gazeZ+eye->lift-.81f*press+.32f*t*gaze+.52f*close);
    lower+=q*(.19f*m->gazeZ+1.24f*press-.11f*t*gaze+.74f*close);
    if(upper<lower+.55f*q)upper=lower+.55f*q;
    return (Margins){t,weight,meet,meet+(lower-meet)*m->opening,meet+(upper-meet)*m->opening};
}
// The equatorial skin ring crosses both pupils. Use its *unposed* depth
// to anchor the two pivots, independent of gaze, blinking and light.
void anchorEye(Makeup *m,Vec a,Vec b){
    Iris *eye=m->iris+(b.x>0);
    if(!eye->valid||a.x>eye->x||b.x<eye->x||b.x<=a.x||a.y<29)return;
    float y=a.y+(b.y-a.y)*(eye->x-a.x)/(b.x-a.x);
    // The fitted neutral skin already contains the orbital convexity.
    // Seat the 13.18 mm corneal apex just behind the local rim plane
    // instead of adding a second dome on top of that convexity.
    float inset=clamp(.018f*eye->x,-.6f,.6f);
    eye->recess=eye->rimY>29?clamp(y+4.33f-eye->rimY+.65f,3.5f,5.7f):0;
    eye->center=vec(eye->x-inset,y-8.85f-eye->recess,m->eye+eye->z);
}
// Intersect from a point already near the eyelid, avoiding cancellation
// when a telephoto shot puts the camera thousands of mm from the globe.
static float sphereHit(Vec p,Vec dir,float radius){
    float along=dot(p,dir);
    Vec nearest=sub(p,mul(dir,along));
    float q=radius*radius-dot(nearest,nearest);
    return q>0?-along-root(q):1000.f;
}
// The moving patch and the ray-traced cap share a scleral colour.
// Keep the photographed cast, but exclude lashes and dark iris edges
// when uncovering the part of the white hidden in the source portrait.
static U32 scleraAt(const Makeup *m,const Iris *eye,float lateral,float z){
    float col=clamp(mag(lateral),7.4f,9.6f);
    float sign=lateral<0?-1.f:1.f;
    U32 sample=frontal(m,eye->x+sign*col,eye->z+clamp(z,-1.34f,1.45f));
    float dark=ease((luma(eye->sclera)-luma(sample)-5)/47.f);
    U32 white=mixColor(sample,eye->sclera,(int)(88+168*dark));
    float neutral=ease((158-luma(white))/78.f);
    white=mixColor(white,0xded6ce,(int)(55+51*neutral));
    return mixColor(white,0x9b625c,(int)(73*ease((mag(lateral)-7)/5)));
}
// Distances to the moving rims are measured on the aperture in mm.
// Trace the short path to the overhanging lid in the light direction.
// A grazing key can disappear behind the upper lid before a blink,
// even while the camera still sees the iris.
static float rimLight(const Makeup *m,float below,float above){
    float slope=clamp(m->key.z/clamp(m->key.y,.25f,1),-3,3);
    return m->spark*ease((above-.81f*slope)/1.16f)*ease((below+.54f*slope)/.82f);
}
// The meniscus follows the lower rim rather than a row of photo pixels.
// Contracting the lid narrows the visible pool and shifts its crest.
static float wetRim(const Makeup *m,const Iris *eye,Margins a,float x,float h){
    float gap=a.high-a.low,below=h-a.low;
    if(below<0||below>1.f||gap<=.12f)return 0;
    float inner=ease((.16f-a.t)*1.26f);
    float roll=clamp(eye->squeeze+.42f*(1-m->opening),0,1);
    float fresh=eye->refresh*ease(m->opening);
    float crest=.24f+.13f*inner+.10f*roll+.04f*clamp(eye->glintZ*.23f,-1,1)+.09f*fresh;
    float film=ease(1-sq((below-crest)/(.36f+.12f*inner+.06f*fresh)));
    float visible=ease((gap-below)/.88f)*ease((.99f-mag(a.t))/.30f);
    float dx=x-eye->x-eye->glintX;
    float streak=1/sq(1+sq(dx/2.65f));
    // Sky fill remains weak on the shadowed side. The sharper lobe
    // moves with the corneal apex as gaze and key direction change.
    return visible*film*(19+8*fresh+(127+24*fresh)*streak*rimLight(m,below,gap-below));
}
void traceEye(const Makeup *m,Vec ray,float x,float h,float *depth,float *diffuse,U32 *color){
    const Iris *eye=m->iris+(x>0);
    if(!eye->valid||eye->center.y<1||m->profile<.02f)return;
    Margins lid=margins(m,eye,x);
    float t=clamp(.5f+.5f*h/m->aperture,0,1);
    float gap=lid.high-lid.low;
    float show=ease((m->profile-.02f)/.34f)*ease((.84f-mag(lid.t))/.25f);
    show*=ease(gap*t/1.6f)*ease(gap*(1-t)/2.1f);
    if(show<=0)return;
    // The moving skin ring acts as an aperture. The globe cannot
    // project onto the lids, and no second silhouette is emitted.
    Vec d=localVector(m,ray);
    float length=root(dot(d,d));
    Vec dir=mul(d,1/length);
    float mm=1000/(*depth);
    Vec p=add(sub(m->camera,eye->center),mul(d,mm));
    float hit=sphereHit(p,dir,12.1f);
    // A smaller sphere centred on the rotated optical axis defines
    // the clear cornea. It meets the sclera near the edge of the iris.
    Vec cap=mul(eye->axis,5.38f);
    float front=sphereHit(sub(p,cap),dir,7.8f);
    BOOL clear=front<hit;
    if(clear)hit=front;
    if(mag(hit)>10)return;
    Vec contact=add(p,mul(dir,hit));
    // On an oblique ray the actual surface can be several mm away
    // from the interpolated aperture. Clip against both moving rims
    // at the intersection before changing either colour or depth.
    Margins wet=margins(m,eye,eye->center.x+contact.x);
    float below=eye->z+contact.z-wet.low,above=wet.high-eye->z-contact.z;
    show*=ease(below/.64f)*ease(above/.72f)*ease((1-mag(wet.t))/.22f);
    Vec normal=unit(clear?sub(contact,cap):contact);
    float view=clamp(-dot(normal,dir),0,1);
    show*=ease(view/.36f)*ease((10-mag(hit))/.4f);
    if(show<=0)return;
    // Refract the camera ray through the clear dome into the iris plane.
    float eta=.748f;
    Vec inside=add(mul(dir,eta),mul(normal,eta*view-root(1-eta*eta*(1-view*view))));
    float dist=(dot(contact,eye->axis)-10.34f)/clamp(-dot(inside,eye->axis),.1f,1);
    Vec iris=add(contact,mul(inside,dist));
    float u=dot(iris,eye->right),v=dot(iris,eye->up);
    float radius=root(u*u+v*v);
    // At the cap/sclera intersection the visible iris must vanish,
    // including when the measured iris is larger than the clear dome.
    float join=(sq(12.1f)+sq(5.38f)-sq(7.8f))/(2*5.38f);
    float edge=ease((dot(contact,eye->axis)-join)/.42f);
    float limbus=clear?edge*ease((eye->radius+.21f-radius)/.81f):0;
    // Keep the photographed vessels and colour without dragging a
    // second pupil across the whites as the eye turns.
    float lateral=dot(contact,eye->right);
    U32 paint=scleraAt(m,eye,lateral,dot(contact,eye->up));
    if(limbus>0){
        // Transport the iris pigment between the moving pupil and fixed
        // limbus, keeping both boundaries continuous as the pupil dilates.
        float pupil=eye->pupil>0?eye->pupil:2;
        float source=radius<pupil?radius*2/pupil:
            2+(radius-pupil)*(eye->radius-2)/(eye->radius-pupil);
        float scale=radius>.001f?source/radius:1;
        U32 sample=frontal(m,eye->x+u*scale,eye->z+clamp(v*scale,-3.45f,3.35f));
        U32 fibre=mixColor(irisSample(eye,sample,1),eye->pigment,44);
        float radial=sine(53*u/(radius+.03f)+37*v/(radius+.03f));
        fibre=mixColor(fibre,0xcaa886,(int)((6+5*radial)*ease((radius-1.9f)*.7f)));
        float rim=ease((radius-eye->radius+1.3f)/.82f);
        fibre=mixColor(fibre,0x211719,(int)(78*rim));
        fibre=mixColor(fibre,0x100e12,(int)(178*ease((pupil+.31f-radius)/.62f)));
        paint=mixColor(paint,fibre,(int)(256*limbus));
    }
    // The brow shadows the upper iris. The opposite sector receives
    // light through the clear dome. Rotate that crescent with the key.
    float shade=ease(1-above/2.9f);
    float opposite=-(dot(m->key,eye->right)*u+dot(m->key,eye->up)*v);
    float transmitted=limbus*ease(opposite/3.5f)*ease((radius-eye->pupil)/1.4f)*m->spark;
    paint=mixColor(paint,0xf3c391,(int)(30*transmitted));
    paint=mixColor(paint,0x301d1c,(int)(46*shade));
    Vec half=unit(sub(m->key,dir));
    float direct=rimLight(m,below,above);
    float alignment=clamp(1-dot(normal,half),0,1);
    // A finite light has a penumbra. Test its lower edge separately
    // when the upper lid cuts into the reflected centre of the key.
    float soft=rimLight(m,below,above+.76f);
    // The upper lid uncovers the lower cornea first. During recovery
    // the freshest band tracks the advancing edge. Redistribute energy
    // from the broad reflection into the sharp lobe, never into pigment.
    float fresh=eye->refresh*(.41f+.59f*ease(1-above/4));
    float sharp=.70f+.14f*fresh;
    float spec=sharp*direct/sq(1+(208+56*fresh)*alignment)+(1-sharp)*soft/sq(1+50*alignment);
    spec*=ease(dot(normal,m->key)*6)*(clear?1.f:.06f);
    // A broad reflected sky stays visible with a backlit key. Its
    // position follows the curved surface, independent of iris pigment.
    Vec reflected=add(dir,mul(normal,2*view));
    // Transform world up into the same frame as the reflected ray.
    // A sideways fall should not roll the environment with the face.
    Vec up=unit(vec(m->inverse[0].z,m->inverse[1].z,m->inverse[2].z));
    float altitude=dot(up,reflected);
    float sky=ease((altitude-.12f)*4)*ease((.92f-altitude)*3);
    float fresnel=sq(sq(1-view));
    float sheen=(15+24*limbus+57*fresnel)*sky*ease(above/1.34f);
    // Keep the photographed lash shadow and iris fibres around the
    // limbus. As gaze moves, expose more of the refracted pigment.
    float motion=ease((mag(eye->aimX)+mag(m->gazeZ))*.46f);
    float blend=.59f+.21f*motion+.16f*limbus;
    // Refraction displaces the visible rim even at rest. Suppress the
    // second edge baked into the frontal exposure in this narrow band.
    float border=ease((radius-eye->radius+2)/1.4f)*ease((eye->radius+4-radius)/1.9f);
    blend+=(1-blend)*.82f*border;
    blend+=(1-blend)*eye->oblique;
    // Blend the iris and sclera first. The reflection is on the tear
    // film in front of both and must not dim when gaze is at rest.
    U32 base=mixColor(*color&0xffffff,paint,(int)(256*show*blend));
    float film=show*ease((1-t)*8)*(254*spec+sheen*(1+.22f*fresh));
    *color=mixColor(base,0xfff7ec,minI(256,(int)film))|PERSON;
    *diffuse+=show*(dot(m->key,normal)+.13f*normal.z-*diffuse);
    float distance=mm+show*hit/length;
    if(distance>0)*depth=1000/distance;
}
static BOOL reflexTest(void){
    // A rightward change of stage yaw points down the negative local
    // X axis. Opposing turns mirror, including across the heading seam.
    float lead=turnLead(-326,-326,0),catching=turnLead(-326,8,.28f);
    if(lead> -2||lead< -2.47f||catching<=lead||catching>=0||
       turnLead(-326,-326,-.14f)||turnLead(-326,-326,-.08f)>=0||
       turnLead(-326,0,.4f)||mag(turnLead(326,326,0)+lead)>.001f)return FALSE;
    Object keyed={0};keyed.count=3;
    keyed.keys[1].frame=6;keyed.keys[2].frame=18;keyed.keys[2].pose.angle=54;
    float ahead=keyLead(&keyed,5,24);
    if(ahead> -1.f||keyLead(&keyed,18,24)||keyLead(&keyed,17,24)<=ahead)return FALSE;
    keyed.keys[1].frame*=2;keyed.keys[2].frame*=2;
    if(keyLead(&keyed,10,48)!=ahead)return FALSE;
    keyed.keys[1].hold=TRUE;
    if(keyLead(&keyed,10,48))return FALSE;
    // Heading across the branch cut is a small turn, not a full spin.
    LifeSample track[5]={0};
    for(int i=0;i<5;i++)track[i].falling=TRUE;
    track[0].heading=179;track[2].heading=-179;
    float arc=headArc(track,2,24);
    track[3].heading=42;track[4].heading=-79;
    if(arc<.025f||arc>.034f||arc!=headArc(track,2,24)||headArc(track,4,24))return FALSE;
    track[0].falling=FALSE;
    if(headArc(track,2,24))return FALSE;
    // Re-sampling shifts at the same physical time at twice the FPS
    // yields the same position and never a run-away random walk.
    float peak=0;
    for(int j=0;j<=96;j++){
        Vec a=driftAt(557,j/24.f),b=driftAt(557,2*j/48.f);
        if(a.x!=b.x||a.z!=b.z||dot(a,a)>.020f)return FALSE;
        if(dot(a,a)>peak)peak=dot(a,a);
    }
    float day=pupilRadius(1,0,0,0),close=pupilRadius(1,0,.57f,0);
    float night=pupilRadius(1,1,0,0);
    if(peak<.00025f||close>=day||night<=day||day>=pupilRadius(1,0,0,.5f))return FALSE;
    WCHAR line[132];
    wsprintfW(line,L"Orbit: turn arc %d mrad, pupil near / far / night %d / %d / %d um\r\n",
        (int)(arc*1000),(int)(close*1000+.5f),(int)(day*1000+.5f),(int)(night*1000+.5f));
    logLine(line);
    return TRUE;
}
// Exercise the complete calibration and manual-override paths on a pair
// of symmetric pupils. No project, current frame or photo cache required.
static BOOL focusTest(void){
    U32 *pixels=allocate(PHOTO_PIXELS*sizeof(U32));
    for(int y=0;y<PHOTO_SIDE;y++)for(int x=0;x<PHOTO_SIDE;x++){
        float dx=mag(x-128.f)-31.f;
        pixels[y*PHOTO_SIDE+x]=sq(dx)+sq(y-128.f)<25?0x201913:0xb7a48e;
    }
    Makeup m={0};Features f={0};Rig r={0};
    Projection *p=m.map;
    p->pixels=m.hairGuide=pixels;p->side=PHOTO_SIDE;p->scale=1;
    p->u=p->v=128.5f;m.eyeSpan=1;m.eyeCenter=31;m.eye=110;
    r.makeup=&m;r.features=&f;r.scale=vec(1,1,1);r.cs=1;
    r.eye=vec(0,1,.11f);r.light=vec(0,1,0);f.lid=10;
    fitEyes(&r,1);
    Iris *a=m.iris,*b=m.iris+1;
    BOOL ok=a->valid&&b->valid&&!a->aimX&&!b->aimX;
    Margins open=margins(&m,a,a->x);
    ok=ok&&open.high<a->z+a->radius-.4f;
    r.expression.lidLag=-.32f;
    fitEyes(&r,1);
    Margins delayed=margins(&m,a,a->x);
    ok=ok&&delayed.high<open.high-.31f&&delayed.low==open.low;
    r.expression.lidLag=0;
    // Vertical fixation raises the upper margin farther than the
    // lower one. The nasal attachment must stay put throughout.
    Margins inner=margins(&m,a,a->x+15.4f);
    r.expression.gazeZ=2;
    fitEyes(&r,1);
    Margins up=margins(&m,a,a->x),fixed=margins(&m,a,a->x+15.4f);
    ok=ok&&up.high-open.high>up.low-open.low&&up.low>open.low&&
        fixed.high==inner.high&&fixed.low==inner.low&&a->glintZ>0;
    r.expression.gazeZ=0;
    r.expression.focusMeters=1;
    fitEyes(&r,1);
    float gaze=a->aimX;
    ok=ok&&gaze>.32f&&gaze<.36f&&mag(a->aimX+b->aimX)<.01f;
    r.expression.focusMeters=.05f;
    r.expression.muscle[0].orbital=.83f;
    fitEyes(&r,1);
    Margins left=margins(&m,a,a->x),right=margins(&m,b,b->x);
    ok=ok&&a->aimX>gaze&&a->aimX<=.64f&&b->aimX>=-.64f&&
        left.low>open.low&&left.high<open.high&&mag(right.low-open.low)<.01f;
    EyePreview manual={0};manual.aim=TRUE;r.preview=&manual;
    r.expression.lidLag=.39f;
    fitEyes(&r,1);
    ok=ok&&!a->aimX&&!b->aimX&&b->lift==0&&b->pupil==a->pupil;
    r.expression.gazeX=3;
    fitEyes(&r,0);
    left=margins(&m,a,a->x);
    ok=ok&&a->aimX==3&&b->aimX==3&&left.high==left.low;
    release(pixels);
    return ok;
}
static BOOL lidTest(void);
static BOOL apertureTest(void){
    // A narrow nasal crescent and an equally neutral but dark lash
    // on the other side. Only the visible white should alter the fit.
    Makeup m={0};
    U32 *pixels=allocate(PHOTO_PIXELS*sizeof(U32));
    for(int y=0;y<PHOTO_SIDE;y++)for(int x=0;x<PHOTO_SIDE;x++){
        int row=128-y,col=x-97;
        BOOL band=row>=-2&&row<=2;
        pixels[y*PHOTO_SIDE+x]=band&&col>=6&&col<=10?0xc4c1ba:
            band&&col>=-10&&col<=-6?0x161515:0xb87352;
    }
    Projection p={pixels,NULL,PHOTO_SIDE,0,128.5f,128.5f,1};
    m.aperture=6;m.eyeSpan=1;m.opening=1;
    Iris eye={0};
    eye.x=31;eye.radius=5.7f;
    fitPad(&p,&m,&eye);
    if(padExposure(&eye,31,9)){release(pixels);return FALSE;}
    for(int y=136;y<=140;y++)for(int x=93;x<=101;x++)pixels[y*PHOTO_SIDE+x]=0x945941;
    pixels[138*PHOTO_SIDE+97]=0x1b120e;
    for(int y=142;y<=144;y++)for(int x=93;x<=101;x++)pixels[y*PHOTO_SIDE+x]=0xd49171;
    fitPad(&p,&m,&eye);
    float gain=padExposure(&eye,31,9);
    WCHAR report[116];
    wsprintfW(report,L"Eyelid: lower fold exposure %d / %d permille, flanks %d / %d ppm\r\n",
        (int)(gain*1000),(int)(padExposure(&eye,31,15)*1000),
        (int)(padExposure(&eye,19,9)*1000000),(int)(padExposure(&eye,43,9)*1000000));
    logLine(report);
    if(gain<.09f||gain>.19f||padExposure(&eye,19,9)||padExposure(&eye,43,9)||
        padExposure(&eye,31,15)>-.05f||mag(padExposure(&eye,31,10.999f)-padExposure(&eye,31,11.001f))>.001f){
        release(pixels);return FALSE;
    }
    Margins prior=margins(&m,&eye,23.4f);
    fitMargins(&p,&m,&eye,0);fitMargins(&p,&m,&eye,1);
    Margins nasal=margins(&m,&eye,23.4f);
    BOOL ok=nasal.high<prior.high-.4f&&nasal.low>prior.low+.4f&&
        !eye.upperFit[1]&&!eye.lowerFit[1];
    p.mirror=1;eye.x=-31;
    eye.upperFit[0]=eye.lowerFit[0]=0;
    fitMargins(&p,&m,&eye,0);
    Margins mirror=margins(&m,&eye,-23.4f);
    release(pixels);
    if(!ok||mag(mirror.high-nasal.high)+mag(mirror.low-nasal.low)>.01f)return FALSE;
    // Extreme squint and eccentric fixation cannot cross the margins.
    m.squint=1;m.gazeZ=-2.9f;eye.squeeze=1;eye.lift=-.85f;eye.aimX=4.2f;
    for(int step=0;step<=8;step++){
        m.opening=step*.125f;
        for(int i=-15;i<=15;i++){
            Margins a=margins(&m,&eye,eye.x+i);
            if(step?a.high<=a.low:a.high!=a.low)return FALSE;
        }
    }
    return TRUE;
}
static BOOL limbusTest(void){
    int patch[11][21]={0};
    float prior=5.7f;
    if(irisRadius(patch,prior)!=prior)return FALSE;
    for(int j=4;j<=6;j++)for(int i=0;i<21;i++)
        patch[j][i]=i<4?156:32;
    // An exposed sclera on one side cannot establish iris diameter.
    if(irisRadius(patch,prior)!=prior)return FALSE;
    for(int j=4;j<=6;j++)for(int i=17;i<21;i++)patch[j][i]=156;
    float broad=irisRadius(patch,prior);
    for(int j=4;j<=6;j++)for(int i=0;i<21;i++)
        patch[j][i]=i<6||i>14?156:32;
    float narrow=irisRadius(patch,prior);
    return broad>6&&broad<=6.25f&&narrow<5.45f&&narrow>=5.1f;
}
static BOOL filmTest(void){
    Makeup m={0};
    m.opening=1;m.aperture=6;m.spark=1;m.key=unit(vec(0,1,1));
    Iris eye={0};eye.x=31;eye.pigment=0x49332a;
    if(luma(irisSample(&eye,0xffffff,1))>luma(eye.pigment)+10||
        irisSample(&eye,0xffffff,0)!=0xffffff)return FALSE;
    Margins a=margins(&m,&eye,eye.x);
    float shine=wetRim(&m,&eye,a,eye.x,a.low+.28f);
    // A visible point below the upper margin can still be in its shadow.
    if(shine<90||rimLight(&m,1,.4f)||rimLight(&m,1,3)<.99f)return FALSE;
    float fresh=blinkFilm(33/24.f,49,1);
    if(fresh<.8f||fresh>1||blinkFilm(1.19f,49,1)||blinkFilm(2.35f,49,1)||
        fresh!=blinkFilm(66/48.f,49,1)||blinkFilm(33/24.f,49,0))return FALSE;
    eye.refresh=fresh;
    if(wetRim(&m,&eye,a,eye.x,a.low+.39f)<shine+10)return FALSE;
    eye.refresh=0;
    eye.glintX=4;
    if(wetRim(&m,&eye,a,eye.x,a.low+.28f)>.4f*shine)return FALSE;
    eye.glintX=0;eye.squeeze=.85f;
    Margins raised=margins(&m,&eye,eye.x);
    if(wetRim(&m,&eye,raised,eye.x,a.low+.28f)||
        wetRim(&m,&eye,raised,eye.x,raised.low+.37f)<.8f*shine)return FALSE;
    m.opening=0;
    Margins closed=margins(&m,&eye,eye.x);
    return wetRim(&m,&eye,closed,eye.x,closed.low)==0;
}
// Give the neutral profile a deliberately different colour. It should
// still shape the bridge of the nose while being unable to paint a
// second pupil, an open eye on the closed lid or a seam on moving lips.
static BOOL profileTest(void){
    const U32 front[]={0xdca384,0xdca384,0xdca384,0xdca384};
    const U32 side[]={0x251d21,0x251d21,0x251d21,0x251d21};
    Makeup m={0};
    m.map[0]=(Projection){front,NULL,2,0,128,110,1};
    m.map[2]=(Projection){side,NULL,2,0,120,110,1};
    m.eye=110;m.nose=m.noseV=74;m.mouth=42;m.lipV=178;
    m.lipWidth=24;m.length=113;m.span=m.eyeSpan=1;m.aperture=6;m.skin=front[0];
    m.skinGain[0]=m.skinGain[1]=m.skinGain[2]=1;
    m.trace.rows=110;
    for(int i=0;i<=m.trace.rows;i++)m.trace.edge[i]=152;
    for(int k=0;k<2;k++){
        float x=k?31.f:-31.f;
        Iris *iris=m.iris+k;
        iris->valid=TRUE;iris->x=x;
        // An open portrait can have a lash beyond the corner. Only
        // the temporal skin should replace it during a blink. The
        // medial attachment and open eye must retain their pigment.
        float outer=x+(k?19.f:-19.f),inner=x+(k?-19.f:19.f);
        m.opening=1;
        if(shadeEye(&m,side[0],outer,60,110,FACE_MAP)!=side[0])return FALSE;
        m.opening=.5f;
        int half=luma(shadeEye(&m,side[0],outer,60,110,FACE_MAP));
        m.opening=0;
        int closed=luma(shadeEye(&m,side[0],outer,60,110,FACE_MAP));
        if(half<=luma(side[0])||closed<=half+32||
           shadeEye(&m,side[0],inner,60,110,FACE_MAP)!=side[0])return FALSE;
        for(int j=0;j<5;j++){
            m.profile=.06f+j*.14f;
            for(int b=0;b<=4;b++){
                m.opening=.25f*b;
                m.map[2].pixels=side;
                U32 lid=sampleMakeup(&m,FACE_MAP,x,72,117,NULL,NULL);
                U32 eye=sampleMakeup(&m,CORNEA_MAP,x,72,109,NULL,NULL);
                m.map[2].pixels=front;
                if(lid!=sampleMakeup(&m,FACE_MAP,x,72,117,NULL,NULL)||
                    eye!=sampleMakeup(&m,CORNEA_MAP,x,72,109,NULL,NULL))return FALSE;
            }
        }
    }
    m.map[2].pixels=side;m.profile=.12f;
    U32 bridge=sampleMakeup(&m,FACE_MAP,0,88,74,NULL,NULL);
    int last=0;
    for(int j=0;j<=8;j++){
        m.lipMotion=j*.125f;
        int lip=luma(sampleMakeup(&m,FACE_MAP,6,81,42,NULL,NULL));
        if(lip<=last||bridge!=sampleMakeup(&m,FACE_MAP,0,88,74,NULL,NULL))return FALSE;
        last=lip;
    }
    return last==luma(front[0])&&luma(bridge)<last-60;
}
BOOL globeTest(void){
    if(!limbusTest()||!reflexTest()||!focusTest()||!lidTest()||!profileTest()||
        !filmTest()||!apertureTest())return FALSE;
    if(fixation(1,32,0)!=1||fixation(0,32,1)>=fixation(0,32,2)||
       fixation(0,32,.01f)<-.641f||fixation(0,-32,.01f)!=-fixation(0,32,.01f))return FALSE;
    // Look straight down either optical axis. The 7.8 mm cap must sit
    // in front of the sclera. Closing the eye must block it altogether.
    const U32 texels[4]={0x6a4932,0x6a4932,0x6a4932,0x6a4932};
    Makeup m={0};
    m.map[0].pixels=texels;m.map[0].side=2;
    m.inverse[0]=vec(1,0,0);m.inverse[1]=vec(0,1,0);m.inverse[2]=vec(0,0,1);
    m.eye=110;m.profile=1;m.aperture=6;m.key=vec(0,1,0);
    for(int j=0;j<2;j++){
        float x=j?31.f:-31.f;
        Iris *eye=m.iris+j;
        eye->valid=TRUE;eye->x=x;eye->radius=5.7f;
        eye->axis=m.key;eye->right=m.inverse[0];eye->up=m.inverse[2];
        anchorEye(&m,vec(x-1,78.85f,110),vec(x+1,78.85f,110));
        m.camera=vec(eye->center.x,1080,110);
        float z=1,light=0;
        U32 color=0;
        m.opening=1;m.spark=1;
        traceEye(&m,vec(0,-1,0),x,0,&z,&light,&color);
        if(!(z>1.003f&&z<1.004f&&light>.9f))return FALSE;
        float litDepth=z;
        int lit=luma(color&0xffffff);
        m.key=unit(vec(1,.12f,0));z=1;light=0;color=0;
        traceEye(&m,vec(0,-1,0),x,0,&z,&light,&color);
        if(z!=litDepth||lit<luma(color&0xffffff)+60)return FALSE;
        m.key=vec(0,1,0);
        m.opening=0;z=1;light=0;color=0;
        traceEye(&m,vec(0,-1,0),x,0,&z,&light,&color);
        if(z!=1||light||color)return FALSE;
        // Even an open, interpolated aperture must reject a real ray
        // that only intersects the globe behind the upper lid.
        m.opening=1;m.camera.z+=7;
        traceEye(&m,vec(0,-1,0),x,0,&z,&light,&color);
        if(z!=1||light||color)return FALSE;
    }
    return TRUE;
}
// In the inner canthus a small mound of tissue borders the tear lake.
// Use the same attachment in the geometry and in the wet surface pass.
static float caruncle(const Makeup *m,Margins a,float h){
    float center=a.low+.43f*(a.high-a.low);
    return m->opening*ease(1-sq((a.t+.79f)/.138f)-sq((h-center)/1.47f));
}
static float foldLevel(const Makeup *m,const Iris *eye,float t){
    float arch=clamp(1-t*t,0,1);
    return 2.35f+1.82f*arch+.7f*t+1.15f*(1-m->opening)-.31f*eye->lift;
}
// Contact envelope of the same two spheres that traceEye intersects.
// The sclera sets the base and the rotating clear cap lifts the lid.
static float eyeSurface(const Iris *eye,float x,float z){
    Vec p=sub(vec(x,0,z),eye->center);
    float sclera=root(clamp(146.41f-p.x*p.x-p.z*p.z,0,146.41f));
    Vec c=mul(eye->axis,5.38f);
    float cap=60.84f-sq(p.x-c.x)-sq(p.z-c.z);
    float dome=cap>0?c.y+root(cap):0;
    return eye->center.y+(dome>sclera?dome:sclera);
}
void shapeEye(const Makeup *m,Vec *point,float h){
    float x=point->x*1000;
    const Iris *eye=m->iris+(x>0);
    if(mag(x-eye->x)>18||eye->center.y<=0)return;
    Margins a=margins(m,eye,x);
    float gap=m->aperture;
    float w=a.weight*ease((14-mag(h))/(14-gap));
    float s=clamp(.5f+.5f*h/gap,0,1);
    float z=a.low+(a.high-a.low)*s+h-clamp(h,-gap,gap);
    float y=1000*point->z-m->eye;
    y+=(z-y)*w;
    point->z=.001f*(m->eye+y);
    // At the corners the orbital wall takes over from the sphere. In the
    // central zone place both lids on the actual rotating corneal dome.
    float dx=mag(x)-mag(eye->x),dz=y-eye->z;
    float cap=clamp(1-sq(dx/14.f)-sq(dz/13.f),0,1);
    float depth=(3.45f-eye->recess+.22f*dx)*cap;
    float contact=ease((136-sq(x-eye->center.x)-sq(dz))/68.f);
    float surface=eyeSurface(eye,x,m->eye+y)-1000*point->y;
    // The medial canthal tendon anchors to the nose. Let the tissue
    // bridge the recess between the sclera and the lacrimal crest,
    // instead of following the back slope of the globe into the orbit.
    // The lateral attachment sits deeper and takes over farther out.
    float supportSpan=dx<0?ease((-dx-4.4f)/6.4f):.58f*ease((dx-5.3f)/6.2f);
    if(surface<depth)contact*=1-.83f*supportSpan;
    // Below the lid the orbital septum spans the gap between the globe
    // and cheek. Let the tarsal edge follow the sphere in full, then
    // transfer the load smoothly onto the fitted infraorbital plane.
    // Pulling skin all the way down the sphere leaves a dark trench.
    float d=mag(h)-gap;
    if(h<0&&d>0){
        float span=ease(d/5.9f)*ease((1.06f-mag(a.t))/.45f);
        float pad=clamp(.10f*(eye->recess-2.5f),0,.30f);
        depth+=span*(pad-depth);
        if(surface<depth){
            // As the globe curves away, loose areolar tissue separates
            // the lower plate from the sphere. Keep the free margin on
            // the globe and limit the hollow beneath it continuously.
            // The mobile edge of the lower plate follows the globe.
            // Its base is tethered to the cheek. Spread the slack
            // towards the cheek as the eye turns against the plate.
            float slip=clamp(.17f*mag(eye->aimX)+.22f*mag(m->gazeZ),0,1);
            float travel=ease(d/(2.35f-.35f*slip));
            // The lower lid is backed by the cheek fat pad. A deep
            // socket should not leave an equally deep second hollow.
            // Restore a little definition under active contraction.
            float limit=.42f+.06f*eye->recess+.53f*clamp(eye->squeeze,0,1);
            float gapDepth=depth-surface;
            surface+=travel*(gapDepth-gapDepth*limit/root(limit*limit+gapDepth*gapDepth));
            contact*=1-.98f*span;
        }
    }
    depth+=contact*(surface-depth);
    // Turn the free edge back into the eye. The upper lid is thicker
    // and the supratarsal fold follows its movement during a blink.
    float rim=ease(1-mag(d-.46f)/(d<.46f?1.54f:3.32f));
    float level=foldLevel(m,eye,a.t);
    float fold=ease(1-mag(d-level)/(h>0?1.89f:2.55f));
    // The tarsal plates support the tissue behind the free edge.
    // The upper plate continues farther toward the brow.
    float plate=ease(1-mag(d-1.4f)/(h>0?5.2f:3.2f))*ease((d+1)/1.4f);
    float tarsus=(h>0?1.64f:1.08f)*rim+(h>0?.84f:.67f)*plate*(1-rim)
        -(h>0?.68f:.10f)*fold;
    float width=ease((1.12f-mag(a.t))/.35f);
    float close=1-m->opening;
    // When the lids meet the compressed rows form one continuous cover.
    // Do not expose a ring of bare cornea above or below the seam.
    float skin=close*ease((2.9f-d)/3)*.94f;
    depth+=width*(skin+tarsus*m->opening);
    depth+=.74f*caruncle(m,a,y);
    depth-=.43f*ease(1-sq((a.t+.67f)/.25f)-sq((d-2.8f)/2.5f));
    // Shortening of the lateral orbicularis rolls the lower margin
    // forward and gathers the skin toward the outer corner.
    float press=clamp(eye->squeeze+.33f*(1-m->opening),0,1);
    float lateral=ease((a.t-.30f)*1.4f);
    float band=ease(1-mag(d-1.65f)/3.4f);
    depth+=press*band*(h<0?.62f:.19f)*width*m->opening;
    // The pretarsal band rolls forward as the surrounding muscle
    // shortens. Its lower boundary becomes a shallow moving crease.
    float wrap=press*ease((a.t+.86f)*1.7f);
    if(h<0){
        float foldAt=4.9f-.88f*press-.52f*a.t;
        float valley=ease(1-sq((d-foldAt)/1.9f));
        depth+=wrap*(.61f*band*m->opening-.58f*valley);
        point->z+=.00061f*w*wrap*ease(d*.41f)*m->opening;
        // The inferior septum spans from the tarsal edge to the fixed
        // rim. At closure the plate rotates with the globe and the
        // superficial fat supports a broad ramp instead of folding
        // back against the underside of the cornea a second time.
        if(d>0){
            float edge=eyeSurface(eye,x,m->eye+a.low)-1000*point->y;
            float span=ease(d/(6.7f+.8f*close));
            float seat=clamp(edge,-2.7f,3.6f)+.94f;
            float support=seat*(1-span)+(.12f+.23f*press)*span;
            float carry=(.28f+.69f*close)*ease(d/.95f)*ease((.93f-mag(a.t))/.5f);
            depth+=carry*(support-depth);
        }
    }
    if(h>0)depth+=.44f*ease(1-sq((d-1.6f)/2.1f))*width*m->opening;
    point->x-=.00058f*(x<0?-1.f:1.f)*press*w*lateral;
    point->y+=.001f*w*depth;
    // Recheck after tangential shortening. The upper fold and lower
    // valley may compress the lid but cannot cut into the eyeball.
    float support=contact*ease((d+1.4f)/1.4f);
    if(support>0){
        float floor=eyeSurface(eye,point->x*1000,point->z*1000)+.45f;
        if(h>0)floor+=.24f*m->opening;
        point->y+=support*clamp(.001f*floor-point->y,0,.010f);
    }
}

static BOOL socketTest(Makeup *m,Iris *eye){
    float x=eye->x,side=x>0?1.f:-1.f;
    eye->rimY=79.3f;
    anchorEye(m,vec(x-1,78.85f,110),vec(x+1,78.85f,110));
    eye->axis=vec(0,1,0);
    if(mag(eyeSurface(eye,eye->center.x,110)-78.65f)>.002f)return FALSE;
    // Outward projection at 52 degrees, relative to the orbital rim.
    // A second dome would move the silhouette outward by over 3 mm.
    float edge=-100;
    for(int i=0;i<=48;i++){
        float dx=i*.25f,y=eyeSurface(eye,eye->center.x+side*dx,110);
        float span=.61566f*dx+.78801f*(y-eye->rimY);
        if(span>edge)edge=span;
    }
    if(edge<1||edge>1.5f)return FALSE;
    // A level medial rim should not acquire a deep notch where the
    // globe gives way to the lacrimal tissue. Check both the floor
    // and adjacent half-millimetre samples through the transition.
    m->opening=1;
    for(int row=-1;row<=1;row++){
        float last=0;
        for(int j=0;j<=20;j++){
            Vec q=vec(.001f*(x-side*(4+.5f*j)),.07885f,.110f+.006f*row);
            shapeEye(m,&q,6.f*row);
            if(q.y<.075f||(j&&mag(q.y-last)>.00115f))return FALSE;
            last=q.y;
        }
    }
    // The compressed tarsal seam stays on the moving globe, including
    // off-centre samples on both sides of a diagonally turned eye.
    // First check the point where the lower plate hands off to the
    // cheek. A neutral, level rim must not develop a second eye socket.
    Vec pad=vec(.001f*x,.07885f,.0992f);
    shapeEye(m,&pad,-10.8f);
    if(pad.y<.0785f||pad.y>.07965f)return FALSE;
    // A 4.8 mm strip immediately under the shut lid must continue to
    // bridge the underlying sphere. A moving lower lid may slide along
    // the cheek, but must not form a second hollow as the eye closes.
    m->opening=0;
    float prior=.08f;
    for(int j=0;j<=12;j++){
        float h=-6-.4f*j;
        Vec q=vec(.001f*x,.07885f,(110+h)*.001f);
        shapeEye(m,&q,h);
        if(q.y<.0779f||q.y>.0799f||(j&&mag(q.y-prior)>.00065f))return FALSE;
        prior=q.y;
    }
    eye->squeeze=.56f;
    for(int gaze=-1;gaze<=1;gaze++){
        eye->aimX=3.4f*gaze;m->gazeZ=-1.8f*gaze;
        eye->axis=unit(vec(eye->aimX,10.9f,m->gazeZ));
        for(int step=0;step<=8;step++){
            m->opening=step*.125f;
            for(int i=-2;i<=2;i++){
                float u=.001f*(x+2*i);
                Vec high=vec(u,.07885f,.116f),low=vec(u,.07885f,.104f);
                shapeEye(m,&high,6);
                shapeEye(m,&low,-6);
                float top=1000*high.y-eyeSurface(eye,1000*high.x,1000*high.z);
                float bottom=1000*low.y-eyeSurface(eye,1000*low.x,1000*low.z);
                if(top<.38f||bottom<.38f||top>2.6f||bottom>2.6f)return FALSE;
                if(step?high.z<=low.z:mag(high.z-low.z)+mag(high.y-low.y)>.00001f)return FALSE;
            }
        }
    }
    m->gazeZ=0;
    return TRUE;
}

// Both lids must roll over the actual cap through a blink, including
// when the corneal apex is displaced by an eccentric fixation.
static BOOL lidTest(void){
    Makeup m={0};
    m.eye=110;m.aperture=6;
    for(int j=0;j<2;j++){
        float side=j?1.f:-1.f,x=31*side;
        Iris *eye=m.iris+j;
        eye->valid=TRUE;eye->x=x;
        anchorEye(&m,vec(x-1,78.85f,110),vec(x+1,78.85f,110));
        for(int gaze=-1;gaze<=1;gaze++){
            eye->aimX=3.4f*gaze;eye->axis=unit(vec(eye->aimX,10.9f,0));
            float apex=eyeSurface(eye,eye->center.x,110);
            if(gaze?apex>=83.1f:mag(apex-83.18f)>.001f)return FALSE;
            float prior=-1;
            for(int step=0;step<=8;step++){
                m.opening=step*.125f;
                Vec high=vec(x*.001f,.07885f,.116f),low=vec(x*.001f,.07885f,.104f);
                shapeEye(&m,&high,6);
                shapeEye(&m,&low,-6);
                float gap=high.z-low.z;
                if(gap<=prior||(!step&&(mag(gap)>.00001f||mag(high.y-low.y)>.00001f)))return FALSE;
                prior=gap;
                if(high.y*1000<eyeSurface(eye,x,high.z*1000)+.38f||
                   low.y*1000<eyeSurface(eye,x,low.z*1000)+.38f)return FALSE;
                Margins a=margins(&m,eye,x-side*12);
                float tear=caruncle(&m,a,a.low+.43f*(a.high-a.low));
                if(mag(tear-m.opening)>.01f||caruncle(&m,margins(&m,eye,x+side*12),0))return FALSE;
            }
        }
        if(!socketTest(&m,eye))return FALSE;
    }
    return TRUE;
}

// Short tapered fibres grow from the actual posed margin. Their roots
// travel with the lids and never depend on a light or camera direction.
void lidLashes(Rig *r,Vec start,Vec end,int upper,int index){
    const Makeup *m=r->makeup;
    const Iris *eye=m->iris+(end.x>0);
    if(!eye->valid||(!upper&&m->opening<.01f))return;
    float x=500*(start.x+end.x);
    float t=(mag(x)-mag(eye->x))/15.2f;
    if(t<-.70f||t>.98f)return;
    float coverage=ease((r->projectedHead-210)*.002f);
    U32 seed=index*5893u+(upper?781u:465u)+(U32)m->frontId;
    int count=upper?3:1;
    float lean=random01(&seed)*.22f;
    for(int j=0;j<count;j++){
        float span=.68f+.32f*random01(&seed),turn=random01(&seed);
        Vec base=mixV(start,end,(j+.13f+.71f*random01(&seed))/count);
        float width=upper?.000078f:.000052f;
        float k=(x<0?-1.f:1.f)*(.18f+.48f*t+lean+.12f*(turn-.5f));
        float rise=upper?(.31f*m->opening-.49f):-.32f;
        float curl=upper?.19f+.16f*turn:-.11f;
        float length=(upper?.0049f:.00255f)*span*ease((t+.93f)*2.4f)*ease((1.34f-t)*2.1f);
        if(!upper)length*=ease(m->opening*3);
        Vec mid=add(base,mul(vec(k*.48f,.53f,rise*.55f-.15f*curl),length));
        Vec tip=add(base,mul(vec(k,.95f,rise+curl),length));
        Vec widthV=vec(width,0,.45f*width);
        Vec n=vec(.18f*k,.8f,.35f);
        Vertex a=sample(r,sub(base,widthV),n,0,0),b=sample(r,add(base,widthV),n,0,0);
        Vertex c=sample(r,sub(mid,mul(widthV,.70f)),n,0,0),d=sample(r,add(mid,mul(widthV,.70f)),n,0,0);
        Vertex e=sample(r,tip,n,0,0);
        // Narrow fibres cover only a fraction of a pixel in medium shots.
        a.sheen=b.sheen=c.sheen=d.sheen=e.sheen=.016f;
        U32 color=mixColor(m->hair,m->skin,(int)((upper?108:157)-49*coverage));
        emit(r,a,b,d,color,LASH_MAP);
        emit(r,a,d,c,color,LASH_MAP);
        emit(r,c,d,e,color,LASH_MAP);
    }
}

// The painted outer lash extends beyond the anatomical opening. As
// the temporal tendon closes, expose nearby orbital skin instead of
// leaving the dark outer wedge of the open portrait on the lid.
static U32 templeCover(const Makeup *m,U32 skin,float x,float y,float h,float lateral){
    float t=ease((lateral-8)/7)*ease((28-lateral)/8);
    t*=ease((11-mag(h-.6f))/7)*ease((y-29)/8)*sq(1-m->opening);
    if(t<=0)return skin;
    U32 lower=frontal(m,x,-14),upper=frontal(m,x,8);
    U32 tone=mixColor(lower,upper,(int)(128+10*h));
    tone=mixColor(tone,m->skin,46);
    float trust=.47f+.53f*ease((luma(tone)-luma(skin))/34.f);
    return mixColor(skin,tone,(int)(226*t*trust));
}
U32 shadeEye(const Makeup *m,U32 skin,float x,float y,float z,int part){
    const Iris *eye=m->iris+(x>0);
    if(!eye->valid)return skin;
    float lateral=mag(x)-mag(eye->x);
    if(lateral>10&&m->opening<1)skin=templeCover(m,skin,x,y,z-m->eye,lateral);
    if(mag(x-eye->x)>18)return skin;
    Margins a=margins(m,eye,x);
    float h=z-m->eye,close=1-m->opening;
    float mask=a.weight*ease((y-29)/14);
    float frontalView=ease((m->profile+.04f)/.35f);
    float rim=mag(h)-m->aperture;
    if(part==FACE_MAP){
        // Outside the opening the coordinates remain attached to the
        // moving skin. Do not interpolate the globe's posed Z into it.
        float w=close*ease((6-rim)/4);
        float source=(h>0?1.f:-1.f)*(7.95f+.55f*rim);
        if(w>0){
            // Once stretched over the eye, the thin lid no longer has
            // the same highlight as the photographed supratarsal fold.
            U32 sheet=frontal(m,x,source);
            float roll=ease(1-mag(rim-2.1f)*.25f);
            U32 base=mixColor(sheet,m->skin,53);
            // The upper lid folds at closure. The lower one shortens
            // against the cheek, with only the mobile margin in shadow.
            float shade=h>0?17+32*roll+21*eye->squeeze:5+10*roll+9*eye->squeeze;
            sheet=mixColor(base,0x602f29,(int)clamp(shade,0,80));
            skin=mixColor(skin,sheet,(int)(256*mask*w));
        }
        float line=ease((1.37f-rim)*.87f)*ease((1.01f-mag(a.t))/.32f);
        if(h>0){
            float crease=ease(1-sq((rim-foldLevel(m,eye,a.t))/.98f));
            skin=mixColor(skin,0x462522,(int)(39*mask*crease*m->opening));
        }else if(rim>0){
            // The neutral portrait can already contain a cast shadow
            // under the lower lid. Estimate only its broad component
            // and recover some exposure before applying live lighting.
            // Leave individual skin marks and the lash line intact.
            float band=mask*ease(rim/2.8f)*ease((17+h)/5.2f);
            if(band>0){
                float sourceDepth=-h+w*(h-source);
                float shadow=padExposure(eye,x,sourceDepth);
                float shift=band*shadow*luma(skin);
                int gain=(int)(shift+(shift<0?-.5f:.5f));
                int peak=maxI((int)((skin>>16)&255),maxI((int)((skin>>8)&255),(int)(skin&255)));
                int low=minI((int)((skin>>16)&255),minI((int)((skin>>8)&255),(int)(skin&255)));
                skin+=0x010101u*maxI(-low,minI(gain,255-peak));
            }
            // The original lower lid already has a fold. At closure
            // distribute that contrast over the rising mobile cheek
            // rather than pulling a copy of the fold onto the sphere.
            float pad=mask*ease(rim/1.7f)*ease((17+h)/5)*(.27f+.73f*close);
            if(pad>0){
                U32 cheek=frontal(m,x,h*.35f-14);
                skin=mixColor(skin,cheek,(int)(144*pad));
            }
        }
        return mixColor(skin,mixColor(m->hair,0x41221b,152),(int)(mask*w*line*(h>0?179:94)));
    }
    float t=clamp(.5f+.5f*h/m->aperture,0,1);
    h+=a.weight*(a.low+(a.high-a.low)*t-h);
    float dUpper=mag(h-a.high);
    // Extend the photographed eyelid down over the globe. Its neutral
    // texture lies beyond the lash line, so a closed eye has no residual
    // pupil or sclera even from a steep side view.
    if(close>0){
        float d=h<a.low?a.low-h:h>a.high?h-a.high:0;
        float coverage=ease((9-d)/4)*mask*close;
        float source=h<a.low?-7.4f-d*.40f:7.2f+d*.42f;
        U32 tissue=frontal(m,x,source);
        skin=mixColor(skin,tissue,(int)(256*coverage));
    }
    if(m->opening>.001f&&h>=a.low&&h<=a.high&&frontalView>0){
        // Undo the rotation of a 12 mm globe, then sample the iris in its
        // rest coordinates. The two lid rims clip it in posed coordinates.
        float dx=x-eye->x,dz=h-eye->z;
        float depth=root(clamp(146.41f-dx*dx-dz*dz,0,146.41f));
        Vec contact=vec(dx,depth,dz);
        float u=dot(contact,eye->right),v=dot(contact,eye->up);
        float iris=ease((eye->radius+.94f-root(u*u+v*v))/1.72f);
        float moving=ease((mag(eye->aimX)+mag(m->gazeZ))/1.55f);
        // Neutral and moving passes must both suppress the old catchlight.
        // Only traceEye adds the live key reflection at its true ray hit.
        float neutral=ease((eye->radius+.9f-root(dx*dx+dz*dz))/1.72f);
        U32 globe=irisSample(eye,frontal(m,x,h),neutral);
        if(moving>0){
            U32 white=scleraAt(m,eye,u,v);
            float patch=ease((eye->radius+5.65f-mag(dx))/4.7f);
            U32 raw=frontal(m,eye->x+u,eye->z+clamp(v,-3.4f,3.25f));
            U32 moved=mixColor(white,irisSample(eye,raw,1),(int)(256*iris));
            globe=mixColor(globe,moved,(int)(256*clamp(patch+iris,0,1)*moving));
        }
        // Let the refracted ray place the far pupil. Otherwise its
        // frontal photograph remains visible across the outer canthus.
        globe=mixColor(globe,eye->sclera,(int)(184*eye->oblique*neutral));
        float shade=ease((2.43f-dUpper)*.50f);
        globe=mixColor(globe,0x291218,(int)((39+69*moving)*shade));
        skin=mixColor(skin,globe,(int)(256*frontalView*mask));
    }
    float line=ease((.81f-dUpper)/.78f)*ease((1.02f-mag(a.t))/.34f);
    float lash=(.11f+.71f*close)*line;
    skin=mixColor(skin,mixColor(m->hair,0x291218,136),(int)(256*mask*lash));
    if(m->opening>.03f){
        float inner=caruncle(m,a,h);
        float water=wetRim(m,eye,a,x,h);
        float show=mask*m->opening*frontalView;
        skin=mixColor(skin,0xb67169,(int)(106*show*inner));
        float glint=ease(1-sq((h-a.low-.54f)/.55f)-sq((a.t+.737f)/.063f));
        skin=mixColor(skin,0xffdfcf,(int)((64+100*m->spark)*show*glint));
        skin=mixColor(skin,0xffebdc,(int)(show*water));
    }
    return skin;
}
