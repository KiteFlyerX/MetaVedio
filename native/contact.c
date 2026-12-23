#include "contact.h"
#include "anatomy.h"
#include "team.h"
#include "skid.h"
#include "response.h"
#include "dynamics.h"

static float sizeOf(Vec v){return root(dot(v,v));}
static float greater(float x,float y){return x>y?x:y;}
static float lesser(float x,float y){return x<y?x:y;}
static Vec along(Capsule c,float u){return mixV(c.a,c.b,u);}

// Closest pair on two finite segments, including parallel and point cases.
// The normal always points from the second body to the first one.
BOOL closestContact(Capsule a,Capsule b,Touch *hit){
    Vec x=sub(a.b,a.a),y=sub(b.b,b.a),z=sub(a.a,b.a);
    float xx=dot(x,x),xy=dot(x,y),yy=dot(y,y),xz=dot(x,z),yz=dot(y,z);
    float det=xx*yy-xy*xy,u=0,v=0;
    if(xx>1e-12f&&yy>1e-12f&&det>1e-6f*xx*yy)
        u=clamp((xy*yz-yy*xz)/det,0,1);
    if(yy>1e-12f)v=clamp((yz+xy*u)/yy,0,1);
    if(xx>1e-12f)u=clamp((xy*v-xz)/xx,0,1);
    Vec d=sub(along(a,u),along(b,v));
    float length=sizeOf(d);
    Vec n;
    if(length>1e-6f)n=mul(d,1/length);
    else{
        n=cross(x,y);
        if(dot(n,n)<1e-12f){
            Vec axis=xx>yy?x:y;
            n=cross(axis,vec(0,0,1));
            if(dot(n,n)<1e-12f)n=vec(1,0,0);
        }
        n=unit(n);
    }
    *hit=(Touch){n,u,v,a.radius+b.radius-length,1};
    return hit->depth>0;
}
static Capsule interpolate(Capsule a,Capsule b,float t){
    return (Capsule){mixV(a.a,b.a,t),mixV(a.b,b.b,t),a.radius+(b.radius-a.radius)*t};
}
// Advance to the earliest possible crossing of the separating plane. The
// fastest endpoint on each side bounds any interior point, even if the
// closest feature changes from the side of a limb to its tip mid-frame.
BOOL sweptContact(Capsule fromA,Capsule a,Capsule fromB,Capsule b,Touch *hit){
    float t=0;
    Vec da=sub(a.a,fromA.a),ea=sub(a.b,fromA.b);
    Vec db=sub(b.a,fromB.a),eb=sub(b.b,fromB.b);
    for(int k=0;k<20;k++){
        Touch q;
        closestContact(interpolate(fromA,a,t),interpolate(fromB,b,t),&q);
        if(q.depth>=-.00001f){
            // Allow an existing overlap to separate. Use its old normal
            // only if the centres would pass through to the other side.
            float distance=dot(q.normal,sub(along(a,q.u),along(b,q.v)));
            if(!k&&distance>=0)break;
            q.depth=a.radius+b.radius-distance;
            q.time=t;
            if(q.depth<=0)return FALSE;
            *hit=q;
            return TRUE;
        }
        float speed=greater(dot(q.normal,db),dot(q.normal,eb))-
            lesser(dot(q.normal,da),dot(q.normal,ea))+(a.radius-fromA.radius)+(b.radius-fromB.radius);
        if(speed<=0||-q.depth>speed*(1-t))return FALSE;
        t-=q.depth/speed;
    }
    return closestContact(a,b,hit);
}
BOOL contactGeometryTests(void){
    Capsule wall={{0,0,0},{0,0,1},.06f};
    Capsule hand={{-.4f,-.2f,.5f},{-.4f,.2f,.5f},.04f},end=hand;
    end.a.x=end.b.x=.4f;
    Touch h;
    if(closestContact(hand,wall,&h)||closestContact(end,wall,&h))return FALSE;
    if(!sweptContact(hand,end,wall,wall,&h)||h.time<.37499f||h.time>.37501f||
       h.normal.x>-.999f||h.depth<.4999f||h.depth>.5001f)return FALSE;
    Touch reverse;
    if(!sweptContact(wall,wall,hand,end,&reverse)||dot(h.normal,reverse.normal)>-.9999f)return FALSE;
    Capsule a={{0,0,.25f},{0,0,.25f},.04f},b=a;
    a.a.x=a.b.x=.08f;
    if(!closestContact(a,wall,&h)||h.depth<.01999f||h.depth>.02001f)return FALSE;
    if(!closestContact(a,a,&h)||dot(h.normal,h.normal)<.99f)return FALSE;
    b.a.x=b.b.x=.8f;
    if(sweptContact(a,b,wall,wall,&h))return FALSE;
    a.b.z=.85f;
    if(!closestContact(wall,a,&h)||h.normal.x>-.999f)return FALSE;
    // One segment pivots around an end, then both move at equal speed.
    hand.a=vec(-.3f,.4f,.5f);hand.b=vec(-.3f,-.2f,.5f);end=hand;end.b.x=.6f;
    if(!sweptContact(hand,end,wall,wall,&h)||h.time<=0||h.time>=1)return FALSE;
    end=hand;end.a.x=end.b.x=.3f;b=wall;b.a.x=b.b.x=.6f;
    return !sweptContact(hand,end,wall,b,&h);
}

// Keep the simulated joints in the same unscaled space as bodyMotion.
// The contact query, including the previous frame, is in world metres.
enum { HEAD,CHEST,COLLAR,HIPS,UPPER,FORE=UPPER+2,HAND=FORE+2,
       THIGH=HAND+2,SHIN=THIGH+2,SHOE=SHIN+2,SEGMENTS=SHOE+2 };
typedef struct {Vec base,bend,end,tip,spin;float swivel,freedom,hinge;} Chain;
typedef struct {
    int part,peer,active;
    float u;
    Vec inward,tangent;
    PadState pad;
} SkinMark;
typedef struct Body {
    int index,canShift,swept,link,brace;
    float cs,sn,width,weight,trunkCos,trunkSin,lean;
    Vec origin,scale,shift,step,head,chest,waist,path;
    Chain arms[2],legs[2];
    Capsule previous[SEGMENTS],current[SEGMENTS],raw[SEGMENTS];
    Vec lo,hi;
    PoseCorrection *fix;
    const struct Body *prior;
    SkinMark marks[PRESSURE_SITES];
    int count;
    float dt;
    Vec impulse,angularImpulse,pivot;
    float support[2];
    LinkSystem links;
} Body;
typedef struct {Rig rig;Object object;StudyPose pose;} Sample;
static Vec unscaled(Vec p,float h){p.z/=h;return p;}
static Vec location(const Body *b,Vec a){
    float x=a.x*b->scale.x,y=a.y*b->scale.y;
    return add(b->origin,vec(b->cs*x-b->sn*y,b->sn*x+b->cs*y,b->scale.z*a.z));
}
static Vec localVector(const Body *b,Vec v){
    return vec((b->cs*v.x+b->sn*v.y)/b->scale.x,(b->cs*v.y-b->sn*v.x)/b->scale.y,v.z/b->scale.z);
}
static Capsule bone(const Body *b,Vec a,Vec c,float radius){
    return (Capsule){location(b,a),location(b,c),radius*b->width};
}
static void envelope(Body *b){
    Capsule *c=b->current;
    Vec head=add(b->head,b->shift),chest=add(b->chest,b->shift),waist=add(b->waist,b->shift);
    c[HEAD]=bone(b,head,add(head,vec(0,0,.073f)),.096f);
    c[CHEST]=bone(b,waist,chest,.115f);
    c[COLLAR]=bone(b,mixV(chest,b->arms[0].base,.71f),mixV(chest,b->arms[1].base,.71f),.083f);
    c[HIPS]=bone(b,b->legs[0].base,b->legs[1].base,.088f);
    for(int i=0;i<2;i++){
        Chain *a=b->arms+i,*l=b->legs+i;
        c[UPPER+i]=bone(b,mixV(a->base,a->bend,.10f),a->bend,.053f);
        c[FORE+i]=bone(b,a->bend,a->end,.043f);
        c[HAND+i]=bone(b,a->end,a->tip,.029f);
        c[THIGH+i]=bone(b,mixV(l->base,l->bend,.10f),l->bend,.067f);
        c[SHIN+i]=bone(b,l->bend,l->end,.051f);
        c[SHOE+i]=bone(b,l->end,l->tip,.048f);
    }
}
// Both endpoints come from the unmodified action, independent of draw
// order and playback direction. Sampling never calls the contact pass.
static void sampleBody(Body *b,Sample *tmp,const Project *p,int frame,BOOL adjust){
    int i=b->index;
    Object *o=&tmp->object;
    Pose mark=stagePose(p,p->obj+i,frame,o);
    Rig *r=&tmp->rig;
    *r=(Rig){.cs=1,.shape=&p->profiles[i].shape};
    authoredCues(r,p,i,o,mark,frame);
    if(adjust)r->correction=*b->fix;
    StudyPose *s=&tmp->pose;
    capturePose(r,o,mark,frame,p->fps,s);
    float h=s->height;
    b->origin=mark.position;b->cs=cosine(mark.angle*DEG);b->sn=sine(mark.angle*DEG);
    b->scale=o->size;b->scale.z*=h;
    b->width=s->width*.5f*(o->size.x+o->size.y);
    b->weight=1/clamp(b->width*b->width*b->scale.z,.4f,2.5f);
    b->head=r->drop?unscaled(r->drop->sample->pos[D_HEAD],h):add(unscaled(s->head.origin,h),vec(0,0,1.587f));
    b->chest=unscaled(world(&s->trunk,vec(0,.018f,1.334f)),h);
    b->waist=unscaled(world(&s->trunk,vec(0,0,1.064f)),h);
    LoadPose *load=&s->motion.load;
    const Protection *g=&load->protect;
    b->brace=r->drop||braceMember(r->action,o->id)||(r->action&&r->action->action==HAUL&&skidding(r->route));
    b->link=g->join>0?-g->side:0;
    b->canShift=!r->seated&&!b->brace&&!load->kind;
    b->pivot=s->motion.center;
    b->trunkCos=s->trunk.cs;b->trunkSin=s->trunk.sn;b->lean=s->trunk.lean;
    BOOL left=s->motion.leg[0].flight<=0,right=s->motion.leg[1].flight<=0;
    b->support[0]=left?(right?.5f:1.f):0;
    b->support[1]=right?(left?.5f:1.f):0;
    for(int k=0;k<2;k++){
        const ArmJoints *joint=s->arm+k;
        const LegPose *leg=s->motion.leg+k;
        int side=k?1:-1;
        Chain *a=b->arms+k,*l=b->legs+k;
        a->base=unscaled(joint->shoulder,h);a->bend=unscaled(joint->elbow,h);
        a->end=unscaled(joint->wrist,h);a->tip=unscaled(joint->palm,h);
        // Sleeve patches are material anchors on the upper arm. Preserve
        // the subject's sleeve as well as the helper's planted wrist.
        a->freedom=!liftingHand(load,side)&&!b->brace?1.f:0.f;
        a->hinge=!(b->brace&&!r->helping);
        if(liftingHand(load,side)&&!b->brace){
            float attached=g->side==side?g->plant:g->join;
            a->tip=mixV(a->tip,add(a->end,vec(0,.070f,0)),load->reach*(1-attached));
        }
        l->base=unscaled(leg->hip,h);l->bend=unscaled(leg->knee,h);
        l->end=unscaled(leg->ankle,h);
        Vec toe=vec(0,.146f*s->width*cosine(leg->pitch),.048f+.146f*s->width*sine(leg->pitch));
        l->tip=add(unscaled(leg->sole,h),turn(toe,leg->yaw));
        // The floor constraint has already selected the bend plane at
        // a planted knee. A second self-contact pass must not swivel it.
        l->hinge=leg->kneeLoad?0:side==g->side?1-g->kneel:1;
    }
    envelope(b);
}
// Straighten from a deep squat before turning a knee through an arm.
// Find the shallowest permissible trunk lean with the two wrist targets
// still reachable. Test in the unscaled frame of the two-link arm.
static float straighten(const Body *b,const StudyPose *s){
    const LoadPose *load=&s->motion.load;
    float lean=s->trunk.lean;
    if(!sharedGrip(load)||lean<.59f||load->squat<.50f)return 0;
    float crush=0;
    for(int i=CHEST;i<=COLLAR;i++)for(int j=THIGH;j<SHOE;j++){
        Touch hit;
        if(closestContact(b->current[i],b->current[j],&hit))crush=greater(crush,hit.depth);
    }
    float t=clamp(crush/.074f,0,1);
    if(!t)return 0;
    float deep=clamp((load->squat-.50f)/.49f,0,1);
    float lo=0,hi=(lean-.59f)*t*t*(3-2*t)*deep*deep*(3-2*deep);
    Vec center=s->motion.center,front=vec(-s->trunk.sn,s->trunk.cs,0);
    for(int iter=0;iter<12;iter++){
        float diff=(lo+hi)*.5f,next=lean-diff;
        float gain=s->trunk.leanScale/root(1+next*next);
        float sn=diff*gain,cs=(1+next*lean)*gain;
        BOOL valid=TRUE;
        for(int k=0;k<2;k++){
            const Chain *a=b->arms+k;
            Vec d=sub(a->base,center);
            float y=dot(d,front);
            Vec offset=mul(front,(cs-1)*y-sn*d.z);
            offset.z=sn*y+(cs-1)*d.z;
            Vec arm=sub(add(a->base,offset),a->end);
            if(dot(arm,arm)>.552f*.552f)valid=FALSE;
        }
        if(valid)lo=diff;
        else hi=diff;
    }
    return lo;
}
static Vec lowPoint(Vec a,Vec b){return vec(lesser(a.x,b.x),lesser(a.y,b.y),lesser(a.z,b.z));}
static Vec highPoint(Vec a,Vec b){return vec(greater(a.x,b.x),greater(a.y,b.y),greater(a.z,b.z));}
static BOOL nearBox(Vec lo,Vec hi,Vec otherLo,Vec otherHi,float pad){
    return lo.x<=otherHi.x+pad&&lo.y<=otherHi.y+pad&&lo.z<=otherHi.z+pad&&
        otherLo.x<=hi.x+pad&&otherLo.y<=hi.y+pad&&otherLo.z<=hi.z+pad;
}
static void prepare(Body *b,Sample *tmp,const Project *p,int frame){
    const Object *o=p->obj+b->index;
    b->swept=frame>0;
    b->dt=1.f/p->fps;
    for(int j=1;j<o->count;j++)if(o->keys[j-1].hold&&o->keys[j].frame==frame)b->swept=FALSE;
    sampleBody(b,tmp,p,frame,FALSE);
    memcpy(b->raw,b->current,sizeof b->raw);
    b->fix->straighten=straighten(b,&tmp->pose);
    if(b->fix->straighten)sampleBody(b,tmp,p,frame,TRUE);
    // Estimate the local walking direction without predicting across a
    // held key. Keep the prior contact interval separate from this horizon.
    if(b->canShift){
        int start=maxI(0,frame-p->fps/3),end=minI(p->frames-1,frame+p->fps/3);
        for(int j=1;j<o->count;j++)if(o->keys[j-1].hold){
            if(o->keys[j].frame<=frame)start=maxI(start,o->keys[j].frame);
            else end=minI(end,o->keys[j].frame-1);
        }
        b->path=sub(stagePose(p,o,end,NULL).position,stagePose(p,o,start,NULL).position);
        b->path.z=0;
    }
    if(!b->swept)memcpy(b->previous,b->current,sizeof b->current);
    b->lo=b->hi=b->origin;
    for(int j=0;j<SEGMENTS;j++){
        Capsule a=b->current[j],d=b->previous[j];
        b->lo=lowPoint(b->lo,lowPoint(lowPoint(a.a,a.b),lowPoint(d.a,d.b)));
        b->hi=highPoint(b->hi,highPoint(highPoint(a.a,a.b),highPoint(d.a,d.b)));
    }
}

static BOOL selfPair(int a,int b){
    // Ignore only the shared joints and neighbouring torso surfaces.
    if(b<UPPER)return FALSE;
    if(a<UPPER){
        if(a==COLLAR&&b<FORE)return FALSE;
        if(a==HIPS&&b>=THIGH&&b<SHIN)return FALSE;
        if(a==CHEST&&b>=THIGH&&b<SHIN)return FALSE;
        return TRUE;
    }
    // Adjacent links meet at the joint. The same hand can still hit
    // its upper arm and the same shoe can still hit its thigh.
    if(b==a+2&&(a<THIGH)==(b<THIGH))return FALSE;
    return TRUE;
}
static BOOL intentional(const Body *a,int i,const Body *b,int j){
    if(a->link&&b->link&&i>=FORE&&i<THIGH&&j>=FORE&&j<THIGH&&
       (i&1)==(a->link>0)&&(j&1)==(b->link>0))return TRUE;
    if(a->brace&&b->brace)
        return (i>=HAND&&i<THIGH&&j>=UPPER&&j<HAND)||(j>=HAND&&j<THIGH&&i>=UPPER&&i<HAND);
    return FALSE;
}
static Vec capped(Vec v,float max){
    float d=dot(v,v);
    return d>max*max?mul(v,max/root(d)):v;
}
static Vec rotate(Vec point,Vec axis,float angle){
    float c=cosine(angle);
    return add(add(mul(point,c),mul(cross(axis,point),sine(angle))),mul(axis,dot(axis,point)*(1-c)));
}
static Vec tangent(const Chain *l){
    return cross(unit(sub(l->end,l->base)),sub(l->bend,l->base));
}
static float movable(const Body *b,int segment,BOOL pair){
    if(segment<UPPER)return pair&&b->canShift?.28f*b->weight:0;
    if(segment>=SHOE)return 0;
    const Chain *c=segment<THIGH?b->arms+(segment&1):b->legs+(segment&1);
    if(segment>=HAND&&segment<THIGH)return b->weight*c->freedom;
    return b->weight*greater(c->freedom,.64f*c->hinge);
}
// A reaction on a free arm can turn the shoulder. A hand on a handle
// or a partner leaves just the elbow swivel. Knees also rotate around
// the hip-to-ankle line so the loaded shoe never moves.
static void push(Body *b,int part,float u,Vec impulse){
    Vec delta=localVector(b,impulse);
    if(part<UPPER){
        delta.z=0;
        b->step=add(b->step,delta);
        return;
    }
    Chain *l=(part<THIGH?b->arms:b->legs)+(part&1);
    BOOL palm=part>=HAND&&part<THIGH;
    if(l->freedom){
        Vec arm=localVector(b,sub(along(b->current[part],u),location(b,l->base)));
        l->spin=add(l->spin,mul(cross(arm,delta),1/(dot(arm,arm)+.006f)));
    }
    if(!palm&&l->hinge){
        Vec v=tangent(l);
        float leverage=(part<FORE||(part>=THIGH&&part<SHIN))?.10f+.90f*u:1-u;
        l->swivel+=leverage*l->hinge*dot(v,delta)/(dot(v,v)+.0016f);
    }
}
static void translate(Chain *l,Vec delta){
    l->base=add(l->base,delta);l->bend=add(l->bend,delta);
    l->end=add(l->end,delta);l->tip=add(l->tip,delta);
}
static void project(Body *b,BOOL approaching){
    Vec shift=sub(capped(add(b->shift,capped(b->step,approaching?.085f:.026f)),.085f),b->shift);
    b->step=vec(0,0,0);
    BOOL moved=dot(shift,shift)>1e-12f;
    if(moved){
        // Keep the pelvis below the reach limit of BOTH legs.
        for(int i=0;i<2;i++){
            Chain *l=b->legs+i;
            Vec d=sub(add(l->base,shift),l->end);
            float maxZ=root(clamp(.909f*.909f-d.x*d.x-d.y*d.y,0,1));
            shift.z-=greater(0,d.z-maxZ);
        }
        b->shift=add(b->shift,shift);
        b->fix->shift=b->shift;
    }
    for(int k=0;k<2;k++){
        Chain *l=b->legs+k,*a=b->arms+k;
        if(moved){
            translate(a,shift);
            l->base=add(l->base,shift);
            Vec axis=sub(l->end,l->base),n=unit(axis);
            Vec pole=sub(l->bend,mixV(l->base,l->end,.5f));
            Vec bend=unit(sub(pole,mul(n,dot(n,pole))));
            float r=root(clamp(.455f*.455f-.25f*dot(axis,axis),0,.21f));
            l->bend=add(mixV(l->base,l->end,.5f),mul(bend,r));
        }
        if(moved||l->swivel){
            Vec d=rotate(sub(l->bend,l->base),unit(sub(l->end,l->base)),clamp(l->swivel,-.051f,.051f));
            l->bend=add(l->base,d);
            b->fix->legs|=1<<k;b->fix->knee[k]=l->bend;
        }
        float angle=sizeOf(a->spin);
        if(angle>1e-6f){
            Vec axis=mul(a->spin,1/angle);
            angle=lesser(.105f,angle);
            a->bend=add(a->base,rotate(sub(a->bend,a->base),axis,angle));
            // The hand rig retains the authored wrist orientation.
            Vec palm=sub(a->tip,a->end);
            a->end=add(a->base,rotate(sub(a->end,a->base),axis,angle));
            a->tip=add(a->end,palm);
        }
        if(angle>1e-6f||a->swivel||moved){
            Vec d=rotate(sub(a->bend,a->base),unit(sub(a->end,a->base)),clamp(a->swivel,-.101f,.101f));
            a->bend=add(a->base,d);
            b->fix->arms|=1<<k;b->fix->elbow[k]=a->bend;b->fix->wrist[k]=a->end;
        }
        l->swivel=a->swivel=0;
        a->spin=vec(0,0,0);
    }
    envelope(b);
}

// For a passing pair, share the projected shoulder clearance before the
// wrists can become entangled. The correction fades on both sides of the
// encounter and never edits a floor mark or a planted foot.
static void anticipate(Body *a,Body *b){
    if(!a->canShift&&!b->canShift)return;
    Vec path=sub(a->path,b->path),gap=sub(a->origin,b->origin);
    float speed=sizeOf(path);
    if(speed<.01f||gap.z*gap.z>.21f)return;
    Vec normal=vec(-path.y/speed,path.x/speed,0);
    float across=dot(normal,gap);
    if(across<0){across=-across;normal=mul(normal,-1);}
    // Include the sleeve and the natural outward excursion of a swinging
    // elbow. Otherwise clearing the partner can drive a wrist into a hip.
    float space=.304f*(a->width+b->width)-across;
    if(space<=0)return;
    float alongPath=dot(gap,path)/speed;
    float horizon=.23f+lesser(.82f,.65f*speed);
    float t=clamp(1-alongPath*alongPath/(horizon*horizon),0,1);
    float wa=a->canShift?a->weight:0,wb=b->canShift?b->weight:0;
    float yield=t*t*(3-2*t)*clamp((speed-.01f)*5,0,1);
    Vec force=mul(normal,yield*lesser(space,.17f)/(wa+wb));
    a->step=add(a->step,localVector(a,mul(force,wa)));
    b->step=add(b->step,localVector(b,mul(force,-wb)));
}
static void clearance(Body *actors,int count){
    for(int i=0;i<count;i++)for(int j=i+1;j<count;j++)anticipate(actors+i,actors+j);
    for(int i=0;i<count;i++)if(dot(actors[i].step,actors[i].step)>1e-12f)project(actors+i,TRUE);
}
enum { ITERATIONS=6 };
// Transient, unplanned contact. One strongest manifold per pair prevents
// double-counting the same hit at an elbow, a cuff and a wrist. Anchored
// hands and staged palm/sleeve contacts have their own material solver.
typedef struct {int i,j;Touch hit;} Manifold;
static void mark(Body *b,int part,int peer,float u,Vec normal,Vec tangent,float load,float distance){
    if(part>=SHOE||b->brace||(!b->canShift&&part>=HAND&&part<THIGH))return;
    int index=0;
    for(;index<b->count;index++)
        if(b->marks[index].part==part&&b->marks[index].peer==peer)break;
    if(index==PRESSURE_SITES)return;
    if(index==b->count)b->count++;
    SkinMark *m=b->marks+index;
    if(dot(m->inward,normal)<.6f)m->pad=(PadState){0};
    m->part=part;m->peer=peer;m->u=u;m->inward=normal;m->active=1;
    m->pad.shear*=dot(tangent,m->tangent);
    m->tangent=tangent;
    pressPad(&m->pad,load,distance,b->dt,.48f);
}
static void imprint(Body *b,PressureField *out){
    out->impulse=b->impulse;
    out->angularImpulse=b->angularImpulse;
    for(int i=0;i<b->count;i++){
        SkinMark *m=b->marks+i;
        if(!m->active)pressPad(&m->pad,0,0,b->dt,.48f);
        Capsule c=b->current[m->part];
        float depth=.54f*(m->pad.skin+m->pad.deep);
        if(depth<.00003f)continue;
        Vec centre=sub(along(c,m->u),mul(m->inward,c.radius));
        float radius=clamp(1.25f*c.radius,.043f,.11f);
        out->site[out->count++]=(PressureSite){centre,m->inward,
            mul(m->tangent,-.45f*m->pad.shear),depth,radius};
    }
}
void compressSurface(const PressureField *field,Vec *point,Vec *normal){
    // Evaluate a compact indentation with a raised rim. Its radial profile
    // (1-s)^2(1-4s) integrates to zero over a tangent disk, s=r^2/R^2.
    // The gradient also bends the shading normal. Reject the opposite skin.
    Vec moved=*point,shade=*normal;
    for(int i=0;i<field->count;i++){
        const PressureSite *q=field->site+i;
        Vec offset=sub(*point,q->centre);
        float r2=q->radius*q->radius;
        if(dot(offset,offset)>1.25f*r2)continue;
        float z=dot(offset,q->inward);
        Vec radial=sub(offset,mul(q->inward,z));
        float s=dot(radial,radial)/r2;
        float align=clamp(-dot(*normal,q->inward)*1.6f,0,1);
        float fade=align*clamp(1-4*z*z/r2,0,1);
        if(s>=1||!fade)continue;
        float w=fade*(1-s)*(1-s);
        moved=add(moved,add(mul(q->inward,q->depth*w*(1-4*s)),mul(q->shear,w)));
        shade=add(shade,mul(radial,12*q->depth*fade*(1-s)*(2*s-1)/r2));
    }
    *point=moved;*normal=unit(shade);
}
static void applyCollision(Body *b,int part,Vec point,Vec kick){
    Vec moment=cross(sub(point,b->origin),kick);
    b->impulse=add(b->impulse,kick);
    b->angularImpulse=add(b->angularImpulse,moment);
    if(!b->canShift)return;
    int rotor=part<HIPS?THORAX:part==HIPS?HIP_RING:
        (part<FORE?SHOULDER_L:part<HAND?ELBOW_L:part<THIGH?WRIST_L:
            part<SHIN?FEMUR_L:TIBIA_L)+(part&1);
    // The diagnostic moment is about the floor, the rotating system
    // pivots about the pelvis. Translate the reference before rotation.
    Vec arm=sub(point,location(b,add(b->pivot,b->shift)));
    Vec torque=cross(arm,kick);
    applyMoment(&b->links,rotor,vec(b->cs*torque.x+b->sn*torque.y,
        b->cs*torque.y-b->sn*torque.x,torque.z));
    Vec d=localVector(b,mul(kick,b->weight*b->dt/72));
    d.z=-clamp(-d.z,0,.009f);b->step=add(b->step,d);
}
// Undo the sampled upper-body rotation and apply its post-impact frame.
// Use the same roll, slope and yaw order as mesh.h and the wrist solver.
static Vec bendTrunk(const Body *b,Vec p,Vec pivot){
    Vec d=sub(p,pivot);
    const PoseCorrection *fix=b->fix;
    float c=b->trunkCos,s=b->trunkSin;
    float x=c*d.x+s*d.y,y=c*d.y-s*d.x;
    float inv=1/root(1+b->lean*b->lean);
    float h=(d.z+b->lean*y)*inv;
    y=(y-b->lean*d.z)*inv;
    float u=cosine(fix->roll),v=sine(fix->roll);
    float r=u*x+v*h,z=u*h-v*x;
    float lean=b->lean-fix->pitch;
    inv=1/root(1+lean*lean);
    float f=(y+lean*z)*inv;
    Vec world=vec(c*r-s*f,s*r+c*f,(z-lean*y)*inv);
    return add(pivot,turn(world,fix->yaw/DEG));
}
static BOOL recoil(Body *b){
    if(!b->canShift)return FALSE;
    LinkSystem *s=&b->links;
    int n=maxI(1,(int)(240*b->dt+.99f));
    for(int i=0;i<n;i++)turnLinks(s,b->support[0],b->support[1],b->dt/n);
    float yaw=clamp(s->angle[THORAX].z,-.19f,.19f);
    b->fix->yaw=yaw;
    b->fix->pitch=clamp(s->angle[THORAX].x,-.20f,.20f);
    b->fix->roll=clamp(s->angle[THORAX].y,-.18f,.18f);
    if(!yaw&&!b->fix->pitch&&!b->fix->roll&&!dot(s->applied,s->applied))return FALSE;
    Vec pivot=add(b->pivot,b->shift);
    Vec *points[]={&b->head,&b->chest,&b->waist};
    for(int i=0;i<COUNT(points);i++)
        *points[i]=bendTrunk(b,*points[i],b->pivot);
    for(int i=0;i<2;i++){
        Chain *a=b->arms+i;
        Vec *arm[]={&a->base,&a->bend,&a->end,&a->tip};
        for(int j=0;j<COUNT(arm);j++)
            *arm[j]=bendTrunk(b,*arm[j],pivot);
        Vec swivel=sub(s->angle[SHOULDER_L+i],s->angle[THORAX]);
        a->spin=add(a->spin,capped(swivel,.069f));
        Vec thigh=s->angle[FEMUR_L+i];
        b->legs[i].swivel-=clamp(thigh.z-.35f*thigh.y,-.045f,.045f);
        if(b->fix->arms&(1<<i)){
            b->fix->elbow[i]=a->bend;b->fix->wrist[i]=a->end;
        }
    }
    return TRUE;
}
static void respond(Body *a,Body *b,const Manifold *m){
    int i=m->i,j=m->j;
    Touch hit=m->hit;
    Vec n=hit.normal,delta={0};
    // Measure input motion, not the geometric depenetration done in the
    // previous frame. A motionless pair cannot create repeated kicks.
    if(a->prior&&b->prior&&a->swept&&b->swept){
        Vec da=sub(along(a->raw[i],hit.u),along(a->prior->raw[i],hit.u));
        Vec db=sub(along(b->raw[j],hit.v),along(b->prior->raw[j],hit.v));
        delta=sub(da,db);
    }
    float speed=dot(n,delta);
    Vec tangent=sub(delta,mul(n,speed));
    float distance=sizeOf(tangent);
    tangent=distance>1e-7f?mul(tangent,1/distance):vec(0,0,0);
    float dt=a->dt;
    float mass=72/(a->weight+b->weight);
    if(i>=UPPER||j>=UPPER)mass*=.19f;
    float impulse=contactImpulse(-speed/dt,mass,hit.depth,dt);
    float load=clamp(greater(impulse/dt,5400*hit.depth),0,310);
    mark(a,i,b->index,hit.u,n,tangent,load,distance);
    mark(b,j,a->index,hit.v,mul(n,-1),mul(tangent,-1),load,distance);
    if(a==b)return;
    float drag=lesser(.48f*load*dt,mass*distance/dt);
    Vec kick=sub(mul(n,impulse),mul(tangent,drag));
    // A single point for both impulses also cancels the orbital moment
    // of tangential friction when the two soft surfaces overlap.
    Capsule ca=interpolate(a->previous[i],a->current[i],hit.time);
    Capsule cb=interpolate(b->previous[j],b->current[j],hit.time);
    Vec pa=sub(along(ca,hit.u),mul(n,ca.radius));
    Vec pb=add(along(cb,hit.v),mul(n,cb.radius));
    Vec point=mixV(pa,pb,.5f);
    applyCollision(a,i,point,kick);
    applyCollision(b,j,point,mul(kick,-1));
}
static BOOL contact(Body *a,int i,Body *b,int j,int pass,ContactReport *report,Manifold *best){
    Capsule x=pass<0?a->raw[i]:a->current[i],y=pass<0?b->raw[j]:b->current[j];
    Vec lx=lowPoint(x.a,x.b),hx=highPoint(x.a,x.b),ly=lowPoint(y.a,y.b),hy=highPoint(y.a,y.b);
    Capsule u=a->previous[i],v=b->previous[j];
    BOOL sweep=pass>=0&&pass<ITERATIONS&&a->swept&&b->swept;
    if(sweep){
        lx=lowPoint(lx,lowPoint(u.a,u.b));hx=highPoint(hx,highPoint(u.a,u.b));
        ly=lowPoint(ly,lowPoint(v.a,v.b));hy=highPoint(hy,highPoint(v.a,v.b));
    }
    if(!nearBox(lx,hx,ly,hy,x.radius+y.radius))return FALSE;
    Touch hit;
    if(sweep){
        if(!sweptContact(u,x,v,y,&hit))return FALSE;
        if(!pass&&hit.time<1)report->sweeps++;
    }else if(!closestContact(x,y,&hit))return FALSE;
    BOOL pair=a!=b;
    if(pass<0||pass==ITERATIONS){
        float *peak=pair?(pass>0?&report->pairAfter:&report->pairBefore):
            (pass>0?&report->selfAfter:&report->selfBefore);
        *peak=greater(*peak,hit.depth);
        if(pass<0){if(pair)report->pair++;else report->self++;}
        return FALSE;
    }
    if(hit.depth<.00025f)return FALSE;
    if(!pass&&hit.depth>best->hit.depth)*best=(Manifold){i,j,hit};
    float wa=movable(a,i,pair),wb=movable(b,j,pair);
    if(wa+wb<1e-6f)return FALSE;
    Vec impulse=mul(hit.normal,.76f*lesser(hit.depth,.065f)/(wa+wb));
    if(wa>0)push(a,i,hit.u,mul(impulse,wa));
    if(wb>0)push(b,j,hit.v,mul(impulse,-wb));
    return TRUE;
}
static BOOL contacts(Body *a,Body *b,int pass,ContactReport *report){
    BOOL changed=FALSE;
    Manifold best={0};
    if(a!=b&&!nearBox(a->lo,a->hi,b->lo,b->hi,.50f*(a->width+b->width)))return FALSE;
    for(int i=0;i<SEGMENTS;i++)for(int j=a==b?i+1:0;j<SEGMENTS;j++){
        if(a==b?!selfPair(i,j):intentional(a,i,b,j))continue;
        if(contact(a,i,b,j,pass,report,&best))changed=TRUE;
    }
    if(best.hit.depth>0){
        respond(a,b,&best);
        if(a!=b)changed=TRUE;
    }
    return changed;
}
static void resolve(Body *actors,int count,ContactReport *report){
    clearance(actors,count);
    // Jacobi iteration: both actors see the same pre-correction geometry.
    for(int pass=0;pass<ITERATIONS;pass++){
        BOOL changed=FALSE;
        for(int i=0;i<count;i++)for(int j=i;j<count;j++)
            if(contacts(actors+i,actors+j,pass,report))changed=TRUE;
        if(!pass)for(int i=0;i<count;i++)if(recoil(actors+i))changed=TRUE;
        if(!changed)break;
        for(int i=0;i<count;i++)project(actors+i,FALSE);
    }
}
ContactFrame *solveContacts(const Project *p,int frame){
    ContactFrame *out=allocate(sizeof *out);
    int count=0;
    for(int i=0;i<p->count;i++)if(p->obj[i].type==ACTOR)count++;
    if(!count)return out;
    Body *pool=allocate(count*2*sizeof *pool),*actors=pool,*prior=pool+count;
    Sample *tmp=allocate(sizeof *tmp);
    int n=0;
    BOOL keyed=FALSE;
    for(int i=0;i<p->count;i++)if(p->obj[i].type==ACTOR){
        actors[n++].index=i;
        if(p->obj[i].count>1)keyed=TRUE;
    }
    // Keyframed crossings can contain an off-centre strike followed by
    // separation. Reconstruct a short impulse history on arbitrary seeks,
    // reusing two pose buffers. Authored grasps have their own history.
    int history=keyed&&count>1?(p->fps*2+2)/3:1;
    int start=maxI(0,frame-history);
    for(int at=start;at<=frame;at++){
        memset(out,0,sizeof *out);
        if(at!=start){
            Body *swap=prior;prior=actors;actors=swap;
            memset(actors,0,count*sizeof *actors);
        }
        for(int i=0;i<count;i++){
            Body *b=actors+i,*prev=prior+i;
            if(at!=start){
                b->index=prev->index;
                memcpy(b->previous,prev->current,sizeof b->previous);
            }
            b->fix=out->actor+b->index;
            prepare(b,tmp,p,at);
            if(at==start)b->swept=FALSE;
            if(b->swept){
                b->prior=prev;
                for(int k=0;k<prev->count;k++)if(prev->marks[k].active){
                    b->marks[b->count]=prev->marks[k];
                    b->marks[b->count++].active=0;
                }
            }
            if(b->swept&&prev->canShift&&b->canShift)b->links=prev->links;
            else{
                setupLinks(&b->links,b->width,b->scale.z);
                b->links.routed=TRUE;
            }
        }
        if(at==frame)for(int i=0;i<count;i++)for(int j=i;j<count;j++)
            contacts(actors+i,actors+j,-1,&out->report);
        resolve(actors,count,&out->report);
    }
    release(tmp);
    for(int i=0;i<count;i++)imprint(actors+i,out->pressure+actors[i].index);
    for(int i=0;i<count;i++)for(int j=i;j<count;j++)
        contacts(actors+i,actors+j,ITERATIONS,&out->report);
    release(pool);
    return out;
}
