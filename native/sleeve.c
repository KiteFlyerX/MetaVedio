#include "anatomy.h"
#include "bodyfit.h"
#include "cloth.h"

// Continuous garment in material coordinates. Station zero is the shoulder
// centre. Distances follow the upper arm and forearm in the rest pose.
typedef struct { float at,across,deep; } Cut;
static const Cut pattern[]={
    {-.067f,.003f,.004f},{-.062f,.025f,.032f},{-.048f,.043f,.051f},
    {-.024f,.056f,.064f},{.009f,.062f,.070f},{.052f,.061f,.068f},
    {.096f,.055f,.063f},{.164f,.051f,.060f},{.226f,.048f,.055f},
    {.265f,.047f,.050f},{.316f,.050f,.054f},{.369f,.049f,.051f},
    {.426f,.047f,.050f},{.500f,.041f,.045f},{.544f,.037f,.040f},
    {.551f,.039f,.042f},{.557f,.038f,.041f},{.581f,.036f,.038f},
    {.587f,.034f,.036f},{.587f,.023f,.024f}
};
typedef struct {float station,c,d,depth;} PadMark;
typedef struct {
    Vec elbow,upper,lower,lateral;
    float rounding,side;
    const Shoulder *joint;
    const FibreBand *bands;
    const MuscleBank *bank;
    const Fabric *panel;
    PadMark tips[5];
    const HandLoad *hand;
    float cs,sn;
} Sleeve;
typedef struct {Vec centre,x,y;float s,w,d;} Ring;
static float bell(float d,float span){
    float u=d/span;
    float t=clamp(1-u*u,0,1);
    return t*t;
}
static Sleeve sleeveFrame(Vec socket,Vec elbow,Vec wrist,float side,const Shoulder *joint){
    Vec upper=unit(sub(elbow,socket)),lower=unit(sub(wrist,elbow));
    // Use the plane of flexion, never the sign of the vertical axis.
    // The frame thus survives the wrist rising above the elbow.
    Vec plane=cross(upper,lower);
    plane=mul(plane,clamp(plane.x*5,-1,1));
    float bend=clamp(1-dot(upper,lower),0,1.8f);
    Vec lateral=unit(add(plane,vec(.55f,0,0)));
    return (Sleeve){elbow,upper,lower,lateral,.048f+.066f*bend,side,joint};
}
static Ring station(const Sleeve *s,Cut cut){
    // Quadratic arc tangent to both shafts. Increase bend radius with
    // flexion to keep the concave surface from folding through itself.
    float d=cut.at-.316f,h=s->rounding;
    float u=clamp(.5f+.5f*d/h,0,1);
    Vec centre=add(s->elbow,mul(s->upper,d));
    centre=add(centre,mul(sub(s->lower,s->upper),d<h?h*u*u:d));
    Vec dir=unit(mixV(s->upper,s->lower,u));
    Vec y=unit(cross(s->lateral,dir)),x=cross(dir,y);
    return (Ring){centre,x,y,cut.at,cut.across,cut.deep};
}
// Signed longitudinal strain. The outside of the elbow lengthens as the
// inside shortens; the shoulder crest slides toward the raised humerus.
static Vec skinEnvelope(const Sleeve *s,const Ring *r,float c,float d,float *strain){
    const Shoulder *q=s->joint;
    float t=r->s/.316f;
    float outer=s->side*c;
    float bend=q->compression;
    float coverage=clamp((t+.17f)*10,0,1)*clamp((.587f-r->s)*130,0,1);
    float clearance=coverage*.005f;
    float across=r->w-clearance,deep=r->d-clearance;
    // Skin follows the loaded deltoid and biceps. Preserve the elbow
    // crease when those bellies shorten; the cloth rests on this envelope.
    float cap=deltoidScale(q,t,d)-1;
    float bicep=bell(t-.56f+.05f*bend,.32f)*bend;
    across*=1+cap*(.73f+.25f*outer)+.045f*bicep;
    deep*=1+cap*.77f+(.049f+.082f*d)*bicep;
    // Distal tension moves the belly toward the shoulder. Preserve the
    // transverse area while the bulge travels underneath the fabric.
    float upper=bell(t-.52f+.073f*q->flexor,.42f);
    float lower=bell(t-1.33f+.044f*q->forearm,.34f);
    float growth=1+.105f*upper*(d>0?q->flexor:q->extensor)+.048f*lower*q->forearm;
    if(s->bank){
        // Pull the flexor and extensor crests along their individual
        // paths. Transfer thickness between axes without inflating both.
        const TensilePath *path=s->bank->path;
        float b=path[LONG_BICEPS].belly,tr=path[LONG_TRICEPS].belly;
        float inner=bell(t-.53f+.076f*b,.34f)*b*clamp(d+.14f,0,1);
        float back=bell(t-.40f+.064f*tr,.43f)*tr*clamp(.17f-d,0,1);
        float distal=bell(t-.75f,.25f)*path[BRACHIALIS].belly*outer*outer;
        growth+=.052f*inner+.045f*back-.02f*distal;
    }
    deep*=growth;across/=growth;
    float crease=bell(t-1,.34f);
    float inside=clamp(.53f+.52f*d,0,1);
    deep*=1-.26f*bend*crease*inside;
    *strain=-.22f*bend*d*crease+.09f*q->flexion*bell(t-.22f,.46f)*outer;
    float transverse=1-.33f*(*strain);
    Vec normal=add(mul(r->x,c*across),mul(r->y,d*deep));
    Vec slide=mul(cross(r->y,r->x),coverage*(.0035f*q->activation*bell(t-.16f,.38f)
        -.004f*bend*d*bell(t-.88f,.33f)));
    if(s->bands){
        int region=t<1?SOFT_UPPER:SOFT_FOREARM;
        float v=t<1?t:(r->s-.316f)/.271f;
        Vec drift=fibreOffset(&s->bands[region].skin,v,c,d,.5f*(r->w+r->d)*q->width);
        normal=add(normal,add(mul(r->x,drift.x),mul(r->y,drift.y)));
        slide=add(slide,mul(cross(r->y,r->x),drift.z));
    }
    return add(add(r->centre,slide),mul(normal,q->width*transverse));
}
static Vec sleeveVertex(const Sleeve *s,const Ring *r,float c,float d,int folds){
    const Shoulder *q=s->joint;
    float t=r->s/.316f,outer=s->side*c,bend=q->compression;
    float inside=clamp(.53f+.52f*d,0,1);
    float strain;
    Vec skin=skinEnvelope(s,r,c,d,&strain);
    float ease=0;
    Swatch h={0,0,.005f};
    if(s->panel){
        h=clothAt(s->panel,c,d,r->s/.587f);
        Vec normal=add(mul(r->x,c),mul(r->y,d));
        Vec tangent=add(mul(r->x,-d),mul(r->y,c));
        Vec movement=add(mul(normal,h.skin*q->width),mul(tangent,h.skew));
        skin=add(skin,add(movement,mul(cross(r->y,r->x),h.slide+h.carry)));
    }
    float pressed=clamp(h.pressure*185,0,1);
    float cuff=clamp((r->s-.52f)*31,0,1);
    if(folds){
        // Shortening is concentrated on the inside of the joint. The
        // fold crests wrap obliquely and fade on the stretched outside.
        float ruck=bell(t-1,.48f)*(.15f+.85f*inside)*clamp(1-strain*2,.45f,1.2f);
        float angle=t+.054f*outer-.038f*d+.026f*q->lag+3*h.carry-2*h.traction;
        float first=sine(31*angle+1.8f*d);
        float second=sine(47*angle-2.8f*outer);
        ease+=ruck*(.0016f+.0059f*bend)*(.78f*first+.37f*second);
        float toSeam=bell(t-.32f,.39f)*clamp(.51f-.46f*outer,0,1);
        ease+=toSeam*q->activation*.0047f*sine(26*t+3*d+1.8f*outer+q->lag);
        ease+=bell(t-1.60f,.14f)*.0026f*sine(43*t-2*outer+d);
        // Slightly fuller back and inside seam; both travel with the cloth.
        ease+=.0013f*bell(d+.29f,.15f)*clamp(-outer,0,1);
        ease*=clamp((t+.04f)*8,0,1)*clamp((1.75f-t)*15,0,1)*(1-.62f*pressed);
    }
    // Keep the innermost valley outside the skin. Cuff and top close
    // towards the body where the pattern has no allowance.
    float coverage=clamp((t+.17f)*10,0,1)*clamp((.587f-r->s)*130,0,1);
    float gap=h.gap+ease-.004f*strain;
    float compression=.24f*h.pressure;
    if(q->indent&&(q->rear?d<0:d>0)){
        // Broader soft tissue displacement under the heel of the hand.
        // Cloth gathers into a pair of ridges outside the contact patch.
        float along=r->s-(q->station?q->station:.096f);
        float across=c-.5f*s->side;
        float patch=bell(along,.093f)*bell(across,.86f);
        compression+=q->indent*patch;
        float rim=bell(along+.055f,.024f)+bell(along-.065f,.023f);
        Vec axis=add(mul(r->x,c),mul(r->y,d));
        if(q->station){
            // Deep tissue spreads the load. The superficial layer follows
            // the smaller heel of the hand. Carry the folds with elastic
            // shear only; sliding moves the entire pressure centre instead.
            float broad=bell(along,.118f)*bell(across,1.04f);
            float narrow=bell(along,.062f)*bell(across,.69f);
            float deep=q->indent-q->skinDepth;
            float sideRim=bell(along,.075f)*bell(across*across-.49f,.34f);
            float roll=.23f*deep*(rim*bell(across,.88f)+sideRim);
            skin=add(skin,mul(axis,roll-deep*broad-q->skinDepth*narrow));
            skin=sub(skin,mul(s->upper,q->shear*patch));
            gap+=(-.13f*q->indent*narrow+.28f*q->shear*
                (bell(along+.045f,.024f)-bell(along-.056f,.026f))*bell(across,.86f))/q->width;
        }else{
            skin=sub(skin,mul(axis,.67f*q->indent*patch));
            gap+=q->indent*(.30f*rim*bell(across,.92f)-.33f*patch)/q->width;
        }
    }
    // Resolve smaller fingertip dimples on top of the broad palm patch.
    // A shallow rim returns part of the displaced volume to the cloth.
    if(s->hand&&r->s<.29f){
        float depth=0;
        for(int i=0;i<5;i++){
            const PadMark *tip=s->tips+i;
            float axial=(r->s-tip->station)/.023f;
            float dist=axial*axial+17*((c-tip->c)*(c-tip->c)+(d-tip->d)*(d-tip->d));
            if(dist<2)depth+=tip->depth*(bell(dist,1)-.21f*bell(dist-1.2f,.8f));
        }
        skin=sub(skin,mul(add(mul(r->x,c),mul(r->y,d)),depth));
        compression+=clamp(depth,0,.003f);
    }
    // Project after palm and fingertip contact. The raised cuff is sewn
    // down, while the elbow can hold a pleat on its shortened side.
    float base=clothDepth(SHIRT_SLEEVE,compression);
    float thickness=base+cuff*(clothDepth(FOLDED_EDGE,compression)-base);
    float slack=clamp(1-3*strain,0,1);
    float room=.005f+(.005f+clamp(ease,0,.005f))*slack;
    room+=cuff*(.0037f-room);
    room=thickness+(room-thickness)*(1-.80f*pressed);
    gap=clamp(gap,thickness,room)*coverage;
    return add(skin,mul(add(mul(r->x,c),mul(r->y,d)),gap*q->width));
}
static Ring sleeveAt(const Sleeve *s,float at){
    for(int i=1;i<COUNT(pattern);i++)if(at<=pattern[i].at){
        Cut a=pattern[i-1],b=pattern[i];
        float t=clamp((at-a.at)/(b.at-a.at),0,1);
        return station(s,(Cut){at,a.across+(b.across-a.across)*t,a.deep+(b.deep-a.deep)*t});
    }
    return station(s,pattern[COUNT(pattern)-1]);
}
// The rendered cloth and the hand solver must use the same surface
// coordinates. Index four is the opposed thumb on the legacy patch.
static PadMark padMark(const Sleeve *s,int i,float u){
    static const float finger[]={.071f,.078f,.073f,.061f};
    const Shoulder *q=s->joint;
    float face=q->rear?-1.f:1.f,at=q->station?q->station:.096f;
    float side=s->side,cs=s->cs,sn=s->sn;
    const FingerPad *pad=s->hand?s->hand->pad+(i==4?THUMB_PAD:i+1):NULL;
    float wrap=pad?clamp(pad->compression*51,0,.32f):0;
    float slide=pad?clamp(pad->surface.shear+.25f*pad->surface.slip,-.005f,.005f):0;
    float along=i==4?-.020f+.040f*u:.017f+finger[i]*u;
    float gap=i==4?.040f+.027f*u:(.027f-.018f*i)*(1+(.23f-.21f*sn)*u);
    float pos=at-along*cs-gap*sn-slide*u;
    Ring ring=sleeveAt(s,pos);
    float radius=.060f*q->width+sn*(.5f*(ring.w+ring.d)+.006f-.060f*q->width);
    float angle=face*((side>0?PI/3:2*PI/3)+side*(gap*cs-along*sn)/radius);
    if(i==4)angle+=side*(wrap+.35f*sn)*u;
    else angle+=side*wrap*u*((i<2?.40f:-.40f)*(1-sn)-sn*.69f);
    float depth=pad?pad->surface.skin+.20f*pad->surface.deep:0;
    return (PadMark){pos,cosine(angle),sine(angle),depth};
}
static void fingerContact(Sleeve *s,const Rig *r){
    s->cs=1;
    if(r->tissue){
        s->bands=r->tissue->side[s->side>0];
        s->bank=r->tissue->bank+(s->side>0);
    }
    if(!r->action||r->action->action!=STUMBLE)return;
    const Brace *p=&r->route->brace;
    const Exchange *x=exchangeAt(p,r->brace.time);
    if(r->helping)return;
    s->hand=x->hand+(s->side>0);
    if(p->event==PARTNER_PULL){
        float roll=.88f*r->brace.reach+clamp(45*s->hand->closure,0,.23f);
        s->cs=cosine(roll);s->sn=sine(roll);
    }
    for(int i=0;i<5;i++)s->tips[i]=padMark(s,i,1);
}

void sleeveRings(const BodyFit *fit,int k,const float *cuts,int count,Vec *out,int sides){
    const ArmJoints *a=fit->arm+k;
    float side=k?1.f:-1.f;
    Sleeve s=sleeveFrame(a->shoulder,a->elbow,a->wrist,side,fit->body->shoulder+k);
    fingerContact(&s,fit->trunk);
    s.panel=fit->trunk->outfit+ARM_PANEL+k;
    for(int j=0;j<count;j++){
        float t=cuts[j];
        Ring section=sleeveAt(&s,t<=1?.316f*t:.316f+.271f*(t-1));
        // Index zero faces the chest opening on the right, the back
        // opening on the left. The shared top edge follows the deltoid.
        for(int i=0;i<sides;i++){
            float angle=2*PI*i/sides;
            Vec p=sleeveVertex(&s,&section,side*sine(angle),side*cosine(angle),1);
            out[j*sides+i]=fittedPoint(fit,p);
        }
    }
}

ContactPatch sleevePatch(Rig *r,Vec socket,Vec elbow,Vec wrist,float side,const Shoulder *q){
    Sleeve s=sleeveFrame(socket,elbow,wrist,side,q);
    fingerContact(&s,r);
    Fabric *panel=NULL;
    if(r->outfit)s.panel=r->outfit+ARM_PANEL+(side>0);
    else if(r->load.kind){
        panel=allocate(sizeof *panel);
        solveFabric(panel,&r->load,SOFT_UPPER,side);
        s.panel=panel;
    }
    float face=q->rear?-1.f:1.f;
    float at=q->station?q->station:.096f;
    Ring mid=sleeveAt(&s,at);
    Vec point=sleeveVertex(&s,&mid,.5f*side,face*.8660254f,1);
    Vec radial=add(mul(mid.x,.5f*side),mul(mid.y,face*.8660254f));
    Vec up=unit(sub(world(r,socket),world(r,elbow)));
    Vec out=unit(sub(world(r,add(point,radial)),world(r,point)));
    ContactPatch contact={world(r,point),out,up};
    const HandLoad *h=s.hand;
    // For traction the wrist turns across the upper arm before loading.
    // Lay the fingers along arcs of the actual sleeve, opposite the thumb.
    if(s.sn){
        Vec across=mul(unit(cross(up,out)),side);
        contact.up=unit(sub(mul(up,s.cs),mul(across,s.sn)));
    }
    for(int i=0;i<(h?5:4);i++)for(int j=0;j<3;j++){
        float u=j==2?1:j==1?.54f:0;
        const FingerPad *pad=h?h->pad+(i==4?THUMB_PAD:i+1):NULL;
        PadMark mark=padMark(&s,i,u);
        Ring ring=sleeveAt(&s,mark.station);
        float c=mark.c,d=mark.d;
        Vec outer=add(mul(ring.x,c),mul(ring.y,d));
        float offset=(i==4?.010f:j==2?.0076f:.0089f)*digitThickness(pad?.5f*pad->compression:q->palm);
        contact.pads[i][j]=world(r,add(sleeveVertex(&s,&ring,c,d,1),mul(outer,offset)));
    }
    release(panel);
    return contact;
}
BOOL sleeveTestCases(void){
    Shoulder q=shoulderAt(vec(0,0,0),1,1,1.335f,1.76f,1.23f);
    Sleeve s=sleeveFrame(vec(0,0,0),vec(0,.316f,0),vec(0,.276f,.268f),1,&q);
    float high=0,low=1;
    for(int i=0;i<COUNT(pattern)-3;i++){
        Ring ring=station(&s,pattern[i]);
        for(int j=0;j<24;j++){
            float c=cosine(j*PI/12),d=sine(j*PI/12),strain;
            Vec skin=skinEnvelope(&s,&ring,c,d,&strain);
            Vec cloth=sleeveVertex(&s,&ring,c,d,1);
            Vec outward=add(mul(ring.x,c),mul(ring.y,d));
            float gap=dot(sub(cloth,skin),outward);
            if(i>=3&&!(gap>=.00119f&&gap<.0161f))return FALSE;
            if(i==10&&j==6&&strain>-.14f)return FALSE;
            if(i==10&&j==18&&strain<.14f)return FALSE;
            if(i>7&&i<12){if(gap>high)high=gap;if(gap<low)low=gap;}
        }
    }
    // Probe the same interpolated cloth used for walking and reaching.
    // Even with a loose pattern the cuff stays close, and elbow pressure
    // closes the air gap without erasing cloth thickness.
    static Fabric panel;
    s.panel=&panel;
    Ring elbow=sleeveAt(&s,.316f),cuff=sleeveAt(&s,.566f);
    float strain,freeGap=0;
    Vec skin=skinEnvelope(&s,&elbow,0,1,&strain);
    for(int pass=0;pass<2;pass++){
        for(int y=0;y<PANEL_Y;y++)for(int x=0;x<PANEL_X;x++)
            panel.grid[y][x]=(Swatch){.gap=.016f,.pressure=pass?.008f:0};
        float gap=dot(sub(sleeveVertex(&s,&elbow,0,1,1),skin),elbow.y)/q.width;
        if(!pass){
            freeGap=gap;
            Vec wrist=skinEnvelope(&s,&cuff,0,1,&strain);
            float sewn=dot(sub(sleeveVertex(&s,&cuff,0,1,1),wrist),cuff.y)/q.width;
            if(!(sewn>.0036f&&sewn<.0038f))return FALSE;
        }else if(!(gap>.00119f&&gap<.0042f&&gap<freeGap-.002f))return FALSE;
    }
    s.panel=NULL;
    // Test actual garment vertices, not just the scalar pad state.
    q.station=.137f;
    Ring centre=sleeveAt(&s,q.station);
    Vec rest=sleeveVertex(&s,&centre,.5f,.8660254f,1);
    Vec backFace=sleeveVertex(&s,&centre,.5f,-.8660254f,1);
    q.indent=.008f;q.skinDepth=.003f;q.shear=.004f;
    Vec motion=sub(sleeveVertex(&s,&centre,.5f,.8660254f,1),rest);
    Vec outward=add(mul(centre.x,.5f),mul(centre.y,.8660254f));
    Vec backMotion=sub(backFace,sleeveVertex(&s,&centre,.5f,-.8660254f,1));
    return high-low>.004f&&dot(motion,outward)<-.007f&&dot(motion,s.upper)<-.0039f&&
        dot(backMotion,backMotion)<1e-10f;
}
enum { SIDES=24 };
void dressArm(Rig *r,Vec socket,Vec elbow,Vec wrist,float side,const Shoulder *q,U32 coat,U32 trim){
    Sleeve s=sleeveFrame(socket,elbow,wrist,side,q);
    fingerContact(&s,r);
    if(r->outfit)s.panel=r->outfit+ARM_PANEL+(side>0);
    int sides=r->detail==2?SIDES:r->detail?16:10;
    if(q->indent)sides=SIDES;
    Vec ring[3][SIDES];
    Vertex row[SIDES+1];
    float distances[3];
    int index=0;
    for(int i=0;i<COUNT(pattern);i++){
        Cut a=pattern[i],b=pattern[minI(i+1,COUNT(pattern)-1)];
        BOOL patch=q->indent>.0001f&&a.at<.27f;
        float pitch=patch?.005f:r->detail==2?.010f:.020f;
        int steps=r->detail||patch?maxI(1,(int)((b.at-a.at)/pitch+.96f)):1;
        for(int k=0;k<steps;k++){
            float t=(float)k/steps;
            Cut cut={a.at+(b.at-a.at)*t,a.across+(b.across-a.across)*t,a.deep+(b.deep-a.deep)*t};
            Ring section=station(&s,cut);
            distances[index%3]=cut.at;
            for(int j=0;j<sides;j++){
                float angle=2*PI*j/sides;
                ring[index%3][j]=sleeveVertex(&s,&section,cosine(angle),sine(angle),r->detail||q->indent>0);
            }
            // The last row is an inward-facing cuff hem.
            int final=i==COUNT(pattern)-1;
            for(int n=index-1;n<=index-1+final;n++){
                if(n<0)continue;
                Vec *lo=ring[maxI(n-1,0)%3],*mid=ring[n%3],*hi=ring[minI(n+1,index)%3];
                float v=distances[n%3];
                U32 color=v>.551f?trim:coat;
                Vertex corner={0},prev={0};
                for(int j=0;j<=sides;j++){
                    int p=j%sides;
                    Vec along=sub(hi[p],lo[p]);
                    Vec around=sub(mid[(p+1)%sides],mid[(p+sides-1)%sides]);
                    Vertex next=sample(r,mid[p],cross(along,around),(float)j/sides,v*2);
                    if(q->indent){
                        float az=2*PI*p/sides;
                        float shade=bell(v-(q->station?q->station:.083f),.117f)*bell(cosine(az)-.5f*side,.91f)*clamp(sine(az)*(q->rear?-3:3),0,1);
                        next.bounce-=.28f*shade*clamp(q->indent/.005f,0,1);
                    }
                    if(n&&j){
                        emit(r,corner,row[j],next,color,CLOTH);
                        emit(r,corner,next,prev,color,CLOTH);
                    }
                    if(n)corner=row[j];
                    row[j]=prev=next;
                }
            }
            index++;
        }
    }
}
