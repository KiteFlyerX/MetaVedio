#include "righting.h"

#define DT (1.f/DROP_HZ)
typedef struct {int a,b;float length,entry;} Rod;
typedef struct {Vec n;float level,impulse;int obstacle;} Plane;
typedef struct {
    Vec p,old,v,rest;
    Vec transmitted;
    int onBox;
    float inv,radius;
    int count;
    Plane touch[4];
} Node;
typedef struct {Node probe;int a,b;float u;} Span;
typedef struct {
    Node node[D_COUNT];
    Rod rod[48];
    Span span[64];
    int spans;
    int count;
    Vec aim;
    float shield;
    float reaching[2];
    TissueInertia lag;
    TissueLag cheek;
    Righting rise;
} Body;

static float length(Vec p){return root(dot(p,p));}
static float ease(float u){u=clamp(u,0,1);return u*u*(3-2*u);}
static Vec mean(Vec a,Vec b){return mul(add(a,b),.5f);}
static Vec fromBox(const SolidBox *b,Vec v){
    return vec(v.x*b->c-v.y*b->s,v.x*b->s+v.y*b->c,v.z);
}
static Vec toBox(const SolidBox *b,Vec v){
    Vec p=sub(v,b->centre);
    return vec(p.x*b->c+p.y*b->s,p.y*b->c-p.x*b->s,p.z);
}
// Sweep a spherical joint against a rounded box, in local coordinates.
// Distance to a convex box is 1-Lipschitz. Advancing by the separation
// cannot skip its surface, even for a thin barrier crossed in one step.
static BOOL sweep(const SolidBox *b,Vec a,Vec end,float radius,Plane *out){
    Vec p=toBox(b,a),q=toBox(b,end),h=b->half;
    Vec delta=sub(q,p);
    float u=0;
    for(int i=0;i<16;i++){
        Vec x=add(p,mul(delta,u));
        Vec nearPt=vec(clamp(x.x,-h.x,h.x),clamp(x.y,-h.y,h.y),clamp(x.z,-h.z,h.z));
        Vec d=sub(x,nearPt);
        float dist=length(d);
        if(dist<.000001f){
            float dx=h.x-(x.x<0?-x.x:x.x),dy=h.y-(x.y<0?-x.y:x.y),dz=h.z-(x.z<0?-x.z:x.z);
            d=dx<dy&&dx<dz?vec(x.x<0?-1.f:1.f,0,0):dy<dz?vec(0,x.y<0?-1.f:1.f,0):vec(0,0,x.z<0?-1.f:1.f);
            nearPt=add(x,mul(d,clamp(dx,0,dy<dz?dy:dz)));
        }else d=mul(d,1/dist);
        if(dist<=radius+.00001f){
            Vec n=fromBox(b,d);
            *out=(Plane){n,dot(add(b->centre,fromBox(b,nearPt)),n)+radius,0,1};
            return TRUE;
        }
        // The tangent plane also bounds the rounded box from outside.
        float closing=-dot(delta,d);
        if(closing<=0)return FALSE;
        u+=(dist-radius)/closing;
        if(u>1)return FALSE;
    }
    return FALSE;
}
static void link(Body *b,int a,int c){
    b->rod[b->count++]=(Rod){a,c,length(sub(b->node[a].p,b->node[c].p))};
}
static void particle(Body *b,int i,Vec p,float kg,float radius){
    Node *n=b->node+i;
    n->rest=n->p=p;n->inv=1/kg;n->radius=radius;
}
static void initBody(Body *b,const DropScene *s){
    *b=(Body){0};
    float w=s->width,h=s->height,m=w*w*h;
    static const Vec aim[]={{0,1,0},{0,-1,0},{-1,0,0},{1,0,0}};
    b->aim=aim[s->cue.direction];
    particle(b,D_CHEST,vec(0,.064f*w,1.278f*h),10*m,.065f*w);
    particle(b,D_BACK,vec(0,-.066f*w,1.278f*h),10*m,.066f*w);
    particle(b,D_HEAD,vec(0,.015f*w,1.666f*h),5.1f*m,.133f*w);
    for(int k=0;k<2;k++){
        float sign=k?1.f:-1.f,x=sign*w;
        particle(b,D_HIP+k,vec(.082f*x,0,.961f*h),8*m,.116f*w);
        particle(b,D_SHOULDER+k,vec(.174f*x,0,1.394f*h),4.3f*m,.090f*w);
        particle(b,D_ELBOW+k,vec(.233f*x,-.019f*h,1.091f*h),1.8f*m,.054f*w);
        particle(b,D_WRIST+k,vec(.245f*x,.078f*h,.841f*h),.93f*m,.039f*w);
        particle(b,D_HAND+k,vec(.254f*x,.120f*h,.745f*h),.48f*m,.022f*w);
        float y=.045f*sign;
        particle(b,D_KNEE+k,vec(.091f*x,y*.6f+.060f*h,.526f*h),6.7f*m,.066f*w);
        particle(b,D_ANKLE+k,vec(.105f*x,y,.092f*h),1.9f*m,.092f*h);
        particle(b,D_TOE+k,vec(.105f*x,y+.163f*w,.037f*h),.59f*m,.037f*h);
        link(b,D_HEAD,D_SHOULDER+k);
        link(b,D_SHOULDER+k,D_ELBOW+k);
        link(b,D_ELBOW+k,D_WRIST+k);
        link(b,D_WRIST+k,D_HAND+k);
        link(b,D_HIP+k,D_KNEE+k);
        link(b,D_KNEE+k,D_ANKLE+k);
        link(b,D_ANKLE+k,D_TOE+k);
    }
    // A tetrahedral cage resists twisting the rib cage through itself.
    for(int i=0;i<=D_BACK;i++)for(int j=0;j<i;j++)link(b,j,i);
}
static Axes frame(Vec right,Vec up){
    Vec z=unit(up),y=cross(z,right);
    if(dot(y,y)<.000001f)y=cross(z,z.y*z.y<.8f?vec(0,1,0):vec(1,0,0));
    y=unit(y);
    return (Axes){cross(y,z),y,z};
}
static Axes trunk(const Node *p){
    Vec x=add(sub(p[3].p,p[2].p),sub(p[1].p,p[0].p));
    Vec z=sub(mean(p[2].p,p[3].p),mean(p[0].p,p[1].p));
    return frame(x,z);
}
static void constrain(Node *a,Node *b,float rest,float factor){
    Vec v=sub(b->p,a->p);
    float d=length(v);
    if(d<.000001f)return;
    Vec change=mul(v,factor*(d-rest)/(d*(a->inv+b->inv)));
    a->p=add(a->p,mul(change,a->inv));
    b->p=sub(b->p,mul(change,b->inv));
}
// Opposing muscle forces leave translation free. Torques act in the
// instantaneous body frame, not in a prescribed world-space trajectory.
static void recruit(Node *a,Node *b,Vec dir,float stiffness){
    Vec d=sub(b->p,a->p),v=sub(b->v,a->v);
    Vec correction=sub(mul(unit(dir),length(sub(b->rest,a->rest))),d);
    Vec dv=mul(sub(mul(correction,stiffness),mul(v,1.28f*root(stiffness))),DT/(a->inv+b->inv));
    a->v=sub(a->v,mul(dv,a->inv));
    b->v=add(b->v,mul(dv,b->inv));
}
// Anticipate a reachable upright obstacle along the chest trajectory.
// The surface must face the actor. The hands can stay engaged after
// contact while the chest slows and the knees settle.
static float anticipate(Body *b,const DropScene *scene,const DropSample *f){
    const Node *chest=b->node+D_CHEST;
    Vec a=chest->p,end=add(a,mul(chest->v,.238f));
    end.z-=.23f;
    float request=0;
    for(int i=0;i<scene->count;i++){
        Plane hit;
        const SolidBox *o=scene->box+i;
        if((sweep(o,a,end,.17f,&hit)||
            (b->shield>.1f&&sweep(o,a,add(a,mul(f->torso.front,.38f)),.17f,&hit)))&&
            dot(hit.n,f->torso.front)<-.43f&&hit.n.z<.6f){
            request=1;break;
        }
    }
    b->shield+=DT*(request-b->shield)/(request?.035f:.16f);
    return b->shield;
}
static void reflex(Body *b,const Axes *a,float protect){
    Node *p=b->node;
    Vec aim=projectAxes(a,b->aim);
    float front=clamp(b->aim.y,0,1),back=clamp(-b->aim.y,0,1);
    for(int k=0;k<2;k++){
        float sign=k?1.f:-1.f;
        float leading=clamp(sign*b->aim.x,0,1);
        float brace=protect*(.42f+.58f*leading+.58f*(front+back));
        Vec arm=vec(sign*(.21f+brace*.39f)+aim.x*.41f*brace,
            -.065f+(.95f*front-.39f*back+.32f*leading)*brace,-1+brace*(1.07f*front+.35f));
        Vec fore=vec(.05f*sign+.41f*aim.x*brace,.35f+(.7f-.82f*back)*brace,
            -.92f+brace*(.9f+front*.53f));
        if(b->shield>.0001f){
            // Elbows fold toward the flanks; wrists oppose the panel
            // and the extended palms reach slightly above the forearms.
            arm=mixV(arm,vec(.47f*sign,.28f,-.92f),b->shield);
            fore=mixV(fore,vec(-.28f*sign,.51f,.64f),b->shield);
        }
        recruit(p+D_SHOULDER+k,p+D_ELBOW+k,rotateAxes(a,arm),84+brace*166);
        recruit(p+D_ELBOW+k,p+D_WRIST+k,rotateAxes(a,fore),98+brace*152);
        Vec hand=unit(sub(p[D_WRIST+k].p,p[D_ELBOW+k].p));
        float nearGround=ease((.23f-p[D_WRIST+k].p.z)/.18f);
        hand.z+=(.09f-hand.z)*nearGround;
        if(b->shield>.0001f)hand=mixV(hand,a->up,b->shield);
        recruit(p+D_WRIST+k,p+D_HAND+k,hand,540);
        float bend=protect*(.48f+.24f*sign+.22f*back);
        recruit(p+D_HIP+k,p+D_KNEE+k,rotateAxes(a,vec(.074f*sign,.16f+bend,-1)),98);
        recruit(p+D_KNEE+k,p+D_ANKLE+k,rotateAxes(a,vec(.083f*sign,-.15f-.86f*bend,-1)),122);
        Vec shin=unit(sub(p[D_KNEE+k].p,p[D_ANKLE+k].p));
        Vec toe=sub(cross(shin,a->right),mul(shin,.32f));
        recruit(p+D_ANKLE+k,p+D_TOE+k,toe,620);
        recruit(p+D_SHOULDER+k,p+D_HEAD,rotateAxes(a,vec(-.174f*sign,.015f+.048f*protect,.272f)),370);
    }
}

// Predict whether an upright surface can be reached from this shoulder.
// A ray along the disturbance selects the near side, including oblique
// panels. Only the hand's contact constraint can supply a wall impulse.
static void braceWall(Body *b,const DropScene *s,DropSample *f,int tick){
    for(int k=0;k<2;k++){
        f->reach[k]=0;
        if(!s->count||tick>DROP_HZ*2)continue;
        Node *p=b->node,*hand=p+D_HAND+k,*shoulder=p+D_SHOULDER+k;
        float h=s->height,side=k?1.f:-1.f,range=.65f*h;
        Vec from=shoulder->p;
        float forward=dot(b->aim,f->torso.front),outward=side*dot(b->aim,f->torso.right);
        Vec axis={0};
        float closest=range;
        Vec travel=add(from,mul(b->aim,range));
        if((outward>.21f||forward>.46f)&&from.z>.50f*h){
            for(int i=0;i<s->count;i++){
                Plane hit;
                if(!sweep(s->box+i,from,travel,hand->radius,&hit))continue;
                float approach=-dot(hit.n,b->aim);
                if(approach<.57f||hit.n.z*hit.n.z>.04f)continue;
                float distance=(dot(from,hit.n)-hit.level)/approach;
                if(distance<.035f||distance>=closest)continue;
                axis=mul(hit.n,-1);closest=distance;
            }
        }
        float target=ease((range-closest)/.13f)*ease((from.z-.50f*h)/(.25f*h));
        float *drive=b->reaching+k;
        *drive+=DT*(target-*drive)/((target>*drive?.045f:.095f)+DT);
        if(closest>=range)axis=b->aim;
        float gate=*drive*(1-ease((tick/(float)DROP_HZ-.91f)/.5f));
        if(gate<=.0001f)continue;
        f->reach[k]=gate;
        // Move the elbow out of the rib cage, flex while approaching
        // and load the palm through a shortening arm. All three pairs
        // apply equal and opposite impulses, never a world-space pin.
        Vec up=vec(0,0,1),tangent=cross(up,axis);
        float reach=clamp(closest/(.56f*h),0,1);
        Vec upper=add(mul(axis,.16f+.78f*reach),mul(up,-.91f+.67f*reach));
        upper=add(upper,mul(tangent,side*-.18f));
        Vec fore=add(mul(axis,.74f+.26f*reach),mul(up,.69f-.54f*reach));
        gate*=relativeLevel(s->cue.physique.strength);
        recruit(shoulder,p+D_ELBOW+k,upper,gate*1260);
        recruit(p+D_ELBOW+k,p+D_WRIST+k,fore,gate*1440);
        recruit(p+D_WRIST+k,hand,add(up,mul(axis,.31f)),gate*1800);
    }
}
// The initial disturbance may be lateral even when the chest is now
// pitching toward the ground. Free the unoccupied arm for a palm plant.
static void braceFloor(Body *b,const DropScene *s,const DropSample *f){
    Node *p=b->node;
    float h=s->height;
    for(int k=0;k<2;k++){
        Node *shoulder=p+D_SHOULDER+k,*elbow=p+D_ELBOW+k,*wrist=p+D_WRIST+k;
        float predicted=shoulder->p.z+clamp(shoulder->v.z,-3,0)*.21f;
        float gate=ease((.91f-predicted/h)/.38f)*ease((.13f-f->torso.front.z)/.39f)*(1-f->reach[k]);
        if(gate<.002f)continue;
        float side=k?1.f:-1.f;
        Vec right=f->torso.right;
        Vec forward=f->torso.up;forward.z=0;
        if(dot(forward,forward)<.04f)forward=f->torso.front;
        forward.z=0;forward=unit(forward);
        float bent=ease((.55f-shoulder->p.z/h)/.37f);
        Vec upper=add(mul(right,.42f*side),mul(forward,-.16f-.67f*bent));
        upper.z=-.91f+.48f*bent;
        Vec fore=add(mul(right,-.23f*side),mul(forward,.74f+.26f*bent));
        fore.z=-.80f+.69f*bent;
        recruit(shoulder,elbow,upper,gate*840);
        recruit(elbow,wrist,fore,gate*1250);
        recruit(wrist,p+D_HAND+k,add(forward,vec(0,0,-.16f)),gate*1400);
    }
}
// Resolve contacts concurrently with bone lengths. Project tangential
// displacement using the same correction budget as the normal impulse.
static void environment(Node *n,const DropScene *s,float indent){
    float radius=n->radius-indent;
    n->count=1;
    n->touch[0]=(Plane){{0,0,1},radius,0,0};
    for(int i=0;i<s->count&&n->count<COUNT(n->touch);i++){
        Plane plane;
        if(sweep(s->box+i,n->old,n->p,radius+.012f,&plane)){
            plane.level-=.012f;
            n->touch[n->count++]=plane;
        }
    }
}
static void contact(Node *n,float mu){
    for(int i=0;i<n->count;i++){
        Plane *c=n->touch+i;
        float depth=c->level-dot(n->p,c->n);
        if(depth<=0)continue;
        Vec d=sub(n->p,n->old),tangent=sub(d,mul(c->n,dot(d,c->n)));
        float friction=c->obstacle?.54f:mu;
        float slide=clamp(friction*depth/(length(tangent)+.0000001f),0,1);
        n->p=add(n->p,sub(mul(c->n,depth),mul(tangent,slide)));
        c->impulse+=depth/(n->inv*DT);
    }
}
// Sweep the lengths of the limbs too. A virtual sample adds no mass.
// Its reaction is distributed to both joints preserving the lever arm.
static void spanContacts(Body *b,const DropScene *s,const DropSample *f){
    static const int pairs[][2]={{D_SHOULDER,D_ELBOW},{D_ELBOW,D_WRIST},{D_HIP,D_KNEE},
        {D_KNEE,D_ANKLE},{D_ANKLE,D_TOE},{D_HIP,D_SHOULDER},{D_SHOULDER,D_HEAD}};
    static const float radius[]={.055f,.044f,.070f,.052f,.039f,.085f,.059f};
    _Static_assert(COUNT(pairs)*8<=64,"too many interior contacts");
    b->spans=0;
    for(int j=0;j<COUNT(pairs);j++)for(int k=0;k<2;k++){
        int a=pairs[j][0]+k,c=pairs[j][1]==D_HEAD?D_HEAD:pairs[j][1]+k;
        Node *l=b->node+a,*r=b->node+c;
        int segments=j==4?2:5;
        for(int i=1;i<segments;i++){
            float u=(float)i/segments,v=1-u;
            Span *sp=b->span+b->spans;
            sp->a=a;sp->b=c;sp->u=u;
            Node *sample=&sp->probe;
            sample->inv=v*v*l->inv+u*u*r->inv;
            sample->p=mixV(l->p,r->p,u);sample->old=mixV(l->old,r->old,u);
            sample->radius=radius[j]*s->width;
            environment(sample,s,v*f->pad[a].skin+u*f->pad[c].skin);
            if(sample->p.z<sample->radius+.025f||sample->count>1)b->spans++;
        }
    }
}
static void solveSpan(Body *b,Span *span,float mu){
    Node *a=b->node+span->a,*c=b->node+span->b,*q=&span->probe;
    float u=span->u;
    Vec point=q->p=mixV(a->p,c->p,u);
    contact(q,mu);
    Vec move=mul(sub(q->p,point),1/q->inv);
    a->p=add(a->p,mul(move,(1-u)*a->inv));
    c->p=add(c->p,mul(move,u*c->inv));
    for(int i=0;i<q->count;i++){
        Plane *p=q->touch+i;
        if(!p->impulse)continue;
        Vec impulse=mul(p->n,p->impulse);
        a->transmitted=add(a->transmitted,mul(impulse,1-u));
        c->transmitted=add(c->transmitted,mul(impulse,u));
        if(p->obstacle)a->onBox=c->onBox=1;
        p->impulse=0;
    }
}
// Inequalities are projected between length iterations, so a blocked
// knee can redirect the hips rather than bending through the torso.
// A limit is a constraint on two segments, not an external torque
// about a frozen axis. The torso endpoints receive the counter-torque.
// Merge gradients at shared endpoints before computing effective mass.
static void stopAxis(Node *a,Node *c,Node *start,Node *end,float minimum){
    Vec ref=sub(end->p,start->p),d=sub(c->p,a->p);
    float size=length(ref);
    if(size<.0001f)return;
    Vec axis=mul(ref,1/size);
    float distance=dot(d,axis),gap=minimum-distance;
    if(gap<=0)return;
    Vec arm=mul(sub(d,mul(axis,distance)),1/size);
    Node *p[]={a,c,start,end};
    Vec g[]={mul(axis,-1),axis,mul(arm,-1),arm};
    float inv=.00001f;
    for(int i=3;i>=0;i--){
        for(int j=0;j<i;j++)if(p[j]==p[i]){
            g[j]=add(g[j],g[i]);g[i]=vec(0,0,0);break;
        }
        inv+=p[i]->inv*dot(g[i],g[i]);
    }
    for(int i=0;i<4;i++)p[i]->p=add(p[i]->p,mul(g[i],.73f*p[i]->inv*gap/inv));
}
// Differentiate the signed knee bend with respect to all three
// positions. Moving only the lower leg creates artificial torque when
// the hip is sliding sideways and the thigh is almost horizontal.
static void hinge(Node *hip,Node *knee,Node *ankle,Vec right,float scale){
    Vec a=sub(knee->p,hip->p),b=sub(ankle->p,knee->p);
    Vec ga=cross(b,right),gc=cross(a,right),gb=mul(add(ga,gc),-1);
    float gap=-.012f*scale*scale-dot(gc,b);
    if(gap<=0)return;
    float denom=hip->inv*dot(ga,ga)+knee->inv*dot(gb,gb)+ankle->inv*dot(gc,gc);
    float lambda=.73f*gap/(denom+.00001f);
    hip->p=add(hip->p,mul(ga,hip->inv*lambda));
    knee->p=add(knee->p,mul(gb,knee->inv*lambda));
    ankle->p=add(ankle->p,mul(gc,ankle->inv*lambda));
}
static void jointStops(Body *b){
    Node *n=b->node;
    Axes basis=trunk(n);
    float scale=length(sub(n[D_HIP].rest,n[D_KNEE].rest))/.44f;
    for(int k=0;k<2;k++){
        Node *hip=n+D_HIP+k,*knee=n+D_KNEE+k,*ankle=n+D_ANKLE+k;
        Node *other=n+D_HIP+1-k,*shoulder=n+D_SHOULDER+k;
        stopAxis(hip,knee,n+D_BACK,n+D_CHEST,-.152f*scale);
        stopAxis(knee,hip,hip,shoulder,-.157f*scale);
        stopAxis(hip,knee,other,hip,-.061f*scale);
        stopAxis(knee,hip,other,hip,-.285f*scale);
        hinge(hip,knee,ankle,basis.right,scale);
        stopAxis(knee,ankle,other,hip,-.182f*scale);
        stopAxis(ankle,knee,other,hip,-.182f*scale);
        stopAxis(shoulder,n+D_HEAD,hip,shoulder,.190f*scale);
        stopAxis(shoulder,n+D_ELBOW+k,n+D_SHOULDER+1-k,shoulder,-.108f*scale);
    }
    for(int k=0;k<2;k++){
        // Prevent hyperflexion and keep the hand on the forearm side.
        static const int ends[][2]={{D_SHOULDER,D_WRIST},{D_HIP,D_ANKLE},{D_ELBOW,D_HAND}};
        static const float ratios[]={.32f,.38f,.70f};
        for(int i=0;i<COUNT(ends);i++){
            Node *a=n+ends[i][0]+k,*c=n+ends[i][1]+k;
            float lower=ratios[i]*length(sub(a->rest,c->rest));
            if(length(sub(a->p,c->p))<lower)constrain(a,c,lower,1);
        }
    }
    for(int i=D_ELBOW;i<D_COUNT;i++)for(int j=0;j<i;j++){
        Node *a=n+i,*c=n+j;
        float gap=a->radius+c->radius;
        Vec d=sub(a->p,c->p);
        if(dot(d,d)<gap*gap)constrain(a,c,gap,.86f);
    }
}
static void compress(Cushion *q,const Node *n,DropSample *f){
    Vec impulse=n->transmitted;
    int obstacle=n->onBox;
    float force=length(impulse)/DT;
    for(int i=0;i<n->count;i++){
        Plane p=n->touch[i];
        impulse=add(impulse,mul(p.n,p.impulse));force+=p.impulse/DT;
        if(p.impulse>0&&p.obstacle)obstacle=1;
    }
    if(force>0){
        f->blocks+=obstacle;
        f->contacts++;q->normal=unit(impulse);
        f->normal+=impulse.z/DT;
    }
    q->radius=n->radius;
    q->force=force;
    float max=.18f*n->radius;
    // Effective compressive response, in metres. A damped core continues
    // to relax after separation while fascia and skin lag behind it.
    float target=max*force/(force+235);
    q->rate+=DT*(6800*(target-q->depth)-111*q->rate);
    q->depth=clamp(q->depth+DT*q->rate,0,max);
    q->fascia+=(q->depth-q->fascia)*DT/(.012f+DT);
    q->skin+=(q->fascia-q->skin)*DT/(.022f+DT);
    Vec shear=sub(n->v,mul(q->normal,dot(q->normal,n->v)));
    q->drag=mixV(q->drag,mul(shear,-.35f*q->skin/(.28f+length(shear))),DT/(.036f+DT));
}
// Coarse inertia lives on the fixed simulation clock. Cloth feels the
// acceleration of the attachment, including an impact between two frames.
static void drapeStep(Drape *d,Vec velocity,const Cushion *pad){
    float pressure=pad->force/(pad->force+140);
    float spring=690+pressure*1200,damping=32+pressure*56;
    Vec impulse=sub(d->velocity,velocity);
    d->velocity=velocity;
    // Implicit spring with a finite slack length. Gravity cancels the
    // motion of the attachment during a ballistic interval.
    impulse.z-=9.81f*DT;
    Vec free=sub(add(d->rate,mul(impulse,.39f)),mul(d->drift,DT*spring));
    d->rate=mul(free,1/(1+DT*damping+DT*DT*spring));
    d->drift=add(d->drift,mul(d->rate,DT));
    float size=length(d->drift);
    if(size>.012f){
        d->drift=mul(d->drift,.012f/size);
        Vec n=unit(d->drift);
        d->rate=sub(d->rate,mul(n,clamp(dot(d->rate,n),0,100)));
    }
}
static void finish(Body *b,const DropScene *s,DropSample *f,int tick){
    Node *n=b->node;
    Vec acceleration[D_COUNT];
    f->contacts=f->blocks=0;f->speed=f->energy=f->normal=0;
    f->palmWall[0]=f->palmWall[1]=0;
    for(int i=0;i<D_COUNT;i++){
        Node *a=n+i;
        a->v=mul(sub(a->p,a->old),1/DT);
        acceleration[i]=sub(a->v,f->cloth[i].velocity);
        float speed=length(a->v);
        if(speed>f->speed)f->speed=speed;
        f->energy+=.5f*speed*speed/a->inv;
        f->pos[i]=a->p;compress(f->pad+i,a,f);
        if(i==D_HAND||i==D_HAND+1){
            for(int j=0;j<a->count;j++){
                Plane hit=a->touch[j];
                if(hit.obstacle&&hit.n.z*hit.n.z<.04f)f->palmWall[i-D_HAND]+=hit.impulse/DT;
            }
        }
        drapeStep(f->cloth+i,a->v,f->pad+i);
    }
    f->torso=trunk(n);
    Vec hip=mean(n[0].p,n[1].p),shoulder=mean(n[2].p,n[3].p);
    f->travel=dot(hip,b->aim);
    Vec head=sub(n[D_HEAD].p,shoulder);
    f->head=frame(f->torso.right,add(head,mul(f->torso.front,.058f*f->guard)));
    // Turn the face away from a frontal floor impact. Let the neck
    // continue to support the head independently of the rib cage.
    float turnAway=ease((-f->torso.front.z-.31f)/.65f)*1.05f;
    if(f->phase)turnAway*=1-ease((f->pos[D_HEAD].z/s->height-.15f)/.37f);
    Vec right=add(mul(f->head.right,cosine(turnAway)),mul(f->head.front,-sine(turnAway)));
    f->head.right=right;f->head.front=cross(f->head.up,right);
    if(s->entry.mass&&tick<.145f*DROP_HZ){
        float t=ease(tick/(.145f*DROP_HZ));
        f->head=frame(mixV(s->entry.headRight,f->head.right,t),mixV(s->entry.headUp,f->head.up,t));
    }
    moveTissue(&b->cheek,projectAxes(&f->head,acceleration[D_HEAD]),f->guard,
        f->pad[D_HEAD].force/210.f,DT);
    f->cheekLag=mul(b->cheek.skin,.31f);
    f->skinLag=0;
    for(int k=0;k<2;k++){
        Vec leg=sub(n[D_KNEE+k].p,n[D_ANKLE+k].p);
        Vec toe=unit(sub(n[D_TOE+k].p,n[D_ANKLE+k].p));
        Vec x=cross(toe,leg);
        if(dot(x,x)<.0001f)x=f->torso.right;
        // The toe centre sits below the ankle. Undo its downward
        // inclination to get the shoe normal, including during swing.
        Vec z=sub(unit(cross(x,toe)),mul(toe,(.055f/.163f)*s->height/s->width));
        f->shoe[k]=frame(x,z);
        // Recruit both sides from the actual joint rates and contact load.
        static const int driver[]={D_ELBOW,D_WRIST,D_KNEE,D_ANKLE,D_HIP,D_SHOULDER};
        FibreLayer target[FIBRE_REGIONS];
        for(int i=0;i<FIBRE_REGIONS;i++){
            int j=driver[i]+k;
            float tone=clamp(.45f*f->guard+.12f*length(n[j].v)+f->pad[j].depth*35,0,1);
            Vec v=projectAxes(&f->torso,n[j].v);
            target[i]=(FibreLayer){vec((k?1:-1)*tone*.004f,clamp(v.y,-2,2)*.002f,tone*.014f),
                .045f*clamp(v.x,-3,3)};
        }
        // The preceding field includes the visible displacement. Remove
        // it before advancing active tissue so it cannot feed itself.
        TissueLag *lag=b->lag.side[k];
        offsetLayers(f->field.side[k],lag,-1);
        advanceBands(f->field.side[k],target,DT);
        for(int i=0;i<3;i++){
            int a=driver[2*i]+k,c=driver[2*i+1]+k;
            Vec delta=projectAxes(&f->torso,mean(acceleration[a],acceleration[c]));
            float load=f->pad[a].force+f->pad[c].force;
            moveTissue(lag+i,delta,f->guard,load/(load+170),DT);
            float lagMetres=length(lag[i].skin);
            if(lagMetres>f->skinLag)f->skinLag=lagMetres;
        }
        offsetLayers(f->field.side[k],lag,1);
    }
}
// The motors may change shape, but cannot inject net momentum into the
// body. Route the opposite impulse through the loaded chain. In flight,
// or for a demand beyond available traction, remove the unsupported
// translation. Only actual ground and object contacts can supply it.
static void driveRise(Body *b,const DropScene *s,const DropSample *f){
    float support[D_COUNT],weight=0,mass=0;
    Vec total={0};
    for(int i=0;i<D_COUNT;i++){
        Node *n=b->node+i;
        Vec d=sub(b->rise.goal[i],n->p);
        float gain=i>=D_ANKLE?56.f:40.f;
        Vec goal=mul(d,clamp(gain*.5f,0,4.f/(.00001f+length(d))));
        Vec dv=mul(sub(goal,n->v),2*gain*DT*b->rise.drive);
        total=add(total,mul(dv,1/n->inv));
        mass+=1/n->inv;
        n->v=add(n->v,dv);
        float gap=n->p.z-n->radius+f->pad[i].skin;
        float demand=b->rise.goal[i].z-n->radius;
        support[i]=ease(1-gap/.009f)*ease(1-demand/.055f)*(i>=D_TOE?.48f:1);
        weight+=support[i];
    }
    Vec transfer={0};
    if(weight>.0001f&&total.z>0){
        float lateral=length(vec(total.x,total.y,0));
        float u=clamp(.94f*s->friction*total.z/(lateral+.00001f),0,1);
        transfer=vec(total.x*u,total.y*u,total.z);
    }
    Vec centre=mul(sub(total,transfer),1/mass);
    for(int i=0;i<D_COUNT;i++){
        Node *n=b->node+i;
        n->v=sub(n->v,add(centre,mul(transfer,n->inv*support[i]/(weight+.000001f))));
    }
    // While curling up, actively extend through a planted palm. Transfer
    // the same impulse to the shoulder and ease off before the hand swings.
    if(b->rise.mode==RISE_PRONE||b->rise.mode==RISE_SEATED){
        float t=b->rise.time;
        float push=ease((t-.29f)/.34f)*(1-ease((t-1.26f)/.39f));
        for(int k=0;k<2;k++){
            Node *hand=b->node+D_HAND+k,*wrist=b->node+D_WRIST+k;
            Node *shoulder=b->node+D_SHOULDER+k;
            float arm=length(sub(shoulder->p,wrist->p))/s->height;
            float force=mass*9.81f*(b->rise.mode==RISE_PRONE?.239f:.124f);
            float impulse=force*push*ease((.608f-arm)/.064f)*DT;
            wrist->v.z-=.45f*wrist->inv*impulse;
            hand->v.z-=.55f*hand->inv*impulse;
            shoulder->v.z+=shoulder->inv*impulse;
        }
    }
}
// Invert the chord of two unit segments. Reduce the half-angle to
// [0,pi/4] before evaluating atan, including near full extension.
static float bendAngle(Vec a,Vec b){
    float c=clamp(dot(a,b),-1,1),x=c<0?-c:c;
    float t=root((1-x)/(1+x));
    float v=2*t*(PI*.25f+(.2447f+.0663f*t)*(1-t));
    return c<0?PI-v:v;
}
// The three gradients form an internal couple. They sum to zero and
// do no work on a common rigid rotation of either side of the hinge.
static void contract(JointDrive *m,Node *p,Node *joint,Node *q,int arm,
                     float goal,float support,float effort,float gain,float width){
    Vec proximal=sub(joint->p,p->p),distal=sub(q->p,joint->p);
    float h=length(proximal),l=length(distal);
    if(h<.01f||l<.01f)return;
    Vec a=mul(proximal,1/h),b=mul(distal,1/l);
    Vec axis=cross(a,b);
    axis=mul(axis,1/clamp(length(axis),.035f,1));
    Vec ga=mul(cross(axis,a),1/h),gc=mul(cross(axis,b),1/l);
    Vec gb=mul(add(ga,gc),-1);
    float rate=dot(ga,p->v)+dot(gb,joint->v)+dot(gc,q->v);
    float bend=bendAngle(a,b);
    m->bend=bend;
    float limit=arm?2.51f:2.39f;
    float request=clamp(1.45f*(clamp(goal,.06f,limit)-bend)-.052f*rate,-1,1);
    float brace=.036f+.21f*effort+.29f*support;
    float torque=0;
    for(int i=0;i<2;i++){
        float sign=i?-1.f:1.f;
        float excitation=clamp(brace+clamp(sign*request,0,1)*.69f+(i?.19f*support:0),0,1);
        float *active=m->activation+i;
        *active+=(excitation-*active)*DT/(DT+(excitation>*active?.026f:.075f));
        // Tendon wrapping around the condyles changes both the moment
        // arm and the path length (its integral over joint excursion).
        float r=(arm?(i?.022f:.032f):(i?.041f:.028f))*width;
        float lever=sign*r*(1+.24f*sine(bend));
        float excursion=sign*r*(bend-.82f+.24f*(cosine(.82f)-cosine(bend)));
        float optimal=h*(arm?.52f:.61f);
        float strain=-excursion/optimal;
        float velocity=lever*rate/optimal;
        float load=*active*clamp(1-3.6f*strain*strain,.15f,1)*clamp(1-.16f*velocity,.19f,1.42f);
        float passive=clamp(strain-.12f,0,.4f);
        float capacity=(arm?470.f:980.f)*width*width;
        float target=capacity*(load+3*passive*passive);
        m->force[i]+=(target-m->force[i])*DT/(DT+.019f);
        // Tendon extension also shortens an isometrically loaded belly.
        float shorten=clamp(excursion/optimal+.063f*m->force[i]/capacity,-.12f,.22f);
        m->shortening[i]+=(shorten-m->shortening[i])*DT/(DT+.032f);
        torque+=lever*m->force[i];
    }
    float excess=clamp(bend-limit,0,.6f);
    float stop=excess*(arm?60.f:120.f)+clamp(rate,0,12)*excess*3;
    m->moment=gain*(torque-stop);
    if(!gain)return;
    float impulse=m->moment*DT;
    p->v=add(p->v,mul(ga,impulse*p->inv));
    joint->v=add(joint->v,mul(gb,impulse*joint->inv));
    q->v=add(q->v,mul(gc,impulse*q->inv));
}
// Angular gradients apply equal and opposite vector impulses on both
// sides of a joint. The axial torque is expressed in N m, not an offset
// from a target joint position. Near extension the lever fades to zero.
static void bendImpulse(Node *a,Node *j,Node *c,float impulse){
    Vec v=sub(j->p,a->p),w=sub(c->p,j->p);
    Vec n=cross(v,w);
    float u=dot(v,v),t=dot(w,w);
    if(u<.0001f||t<.0001f)return;
    n=mul(n,impulse/root(dot(n,n)+.0016f*u*t));
    Vec left=mul(cross(n,v),1/u),right=mul(cross(n,w),1/t);
    a->v=add(a->v,mul(left,a->inv));c->v=add(c->v,mul(right,c->inv));
    j->v=sub(j->v,mul(add(left,right),j->inv));
}
// The torso is a moving frame. Differentiate atan2(front,-up) with
// respect to both bars of that frame as well as the free limb. Dropping
// either reaction would spin the whole body on every reaching motion.
typedef struct { Vec limb,across,lift;float angle; } RootLever;
static RootLever rootLever(const DropSample *f,Vec segment){
    Vec z=f->torso.up,y=f->torso.front;
    Vec x=add(sub(f->pos[3],f->pos[2]),sub(f->pos[1],f->pos[0]));
    Vec trunkAxis=sub(mean(f->pos[2],f->pos[3]),mean(f->pos[0],f->pos[1]));
    float front=dot(segment,y),down=-dot(segment,z);
    float square=down*down+front*front;
    float weight=1/clamp(square,.10f*dot(segment,segment)+.00001f,10);
    Vec arm=mul(add(mul(y,down),mul(z,front)),weight);
    Vec gradient=mul(sub(segment,mul(y,front)),down*weight/clamp(length(cross(z,x)),.001f,5));
    Vec lift=add(mul(segment,front*weight),cross(x,gradient));
    lift=mul(sub(lift,mul(z,dot(z,lift))),.5f/clamp(length(trunkAxis),.001f,5));
    float angle=bendAngle(vec(0,0,-1),unit(vec(0,front,-down)))*(front<0?-1.f:1.f);
    return (RootLever){arm,cross(gradient,z),lift,angle*ease(square/(.18f*dot(segment,segment)+.00001f))};
}
static void rootImpulse(Node *p,int origin,int end,RootLever lever,float impulse){
    p[origin].v=sub(p[origin].v,mul(lever.limb,impulse*p[origin].inv));
    p[end].v=add(p[end].v,mul(lever.limb,impulse*p[end].inv));
    for(int i=0;i<4;i++){
        Vec g=add(mul(lever.across,i&1?1.f:-1.f),mul(lever.lift,i<2?-1.f:1.f));
        p[i].v=add(p[i].v,mul(g,impulse*p[i].inv));
    }
}
static void recruitChain(Body *b,const DropScene *s,DropSample *f,int k,BOOL rising){
    Node *p=b->node;
    const Vec *v=f->pos;
    RootLever shoulder=rootLever(f,sub(v[D_ELBOW+k],v[D_SHOULDER+k]));
    RootLever hip=rootLever(f,sub(v[D_KNEE+k],v[D_HIP+k]));
    Vec shin=unit(sub(v[D_ANKLE+k],v[D_KNEE+k]));
    Vec foot=unit(sub(v[D_TOE+k],v[D_ANKLE+k]));
    JointDrive *arm=&f->joint[1][k],*leg=&f->joint[0][k];
    float q[FLEX_AXES]={clamp(shoulder.angle,-1.2f,2.8f),arm->bend,clamp(hip.angle,-.9f,2.4f),
        leg->bend,clamp(bendAngle(shin,foot)-1.246f,-.95f,.80f)};
    float palm=f->pad[D_HAND+k].force+f->pad[D_WRIST+k].force;
    float sole=f->pad[D_ANKLE+k].force+f->pad[D_TOE+k].force;
    float load=sole/(sole+260),support=palm/(palm+105);
    float reach=f->reach[k],extend=leg->activation[1],flex=leg->activation[0];
    float plant=f->phase==RISE_PLANT?1.f:0;
    float lift=f->phase==RISE_EXTEND?1.f:0;
    float push=.29f*load+.31f*extend+.12f*lift+.29f*q[ANKLE_FLEX];
    float excitation[PATH_COUNT]={
        .81f*arm->activation[0]+.21f*reach,.81f*arm->activation[1]+.38f*support+.24f*reach,
        .93f*arm->activation[0],.63f*extend+.21f*plant,.94f*extend+.14f*lift,
        .80f*flex+.13f*load,.68f*push+.24f*flex,push,.12f+.32f*plant-.46f*q[ANKLE_FLEX],
        .44f*extend+.18f*flex+.24f*load+.27f*lift};
    MuscleBank *bank=f->field.bank+k;
    float strength=relativeLevel(s->cue.physique.strength);
    float stamina=1-s->entry.fatigue[k];
    for(int i=RECTUS_FEMORIS;i<PATH_COUNT;i++)excitation[i]*=stamina;
    pullTendons(bank,q,excitation,s->height,s->width,strength,DT);
    // The existing short-head controller retains local damping. Bias the
    // common motor budget toward the long paths when a hand or foot loads.
    float assist=rising?.23f*b->rise.drive:.055f*f->guard;
    float upper=assist*(.49f+.51f*clamp(support+reach,0,1));
    float lower=assist*(.47f+.53f*load);
    const float *m=bank->moment;
    rootImpulse(p,D_SHOULDER+k,D_ELBOW+k,shoulder,m[ARM_RAISE]*upper*DT);
    rootImpulse(p,D_HIP+k,D_KNEE+k,hip,m[HIP_FLEX]*lower*DT);
    bendImpulse(p+D_SHOULDER+k,p+D_ELBOW+k,p+D_WRIST+k,upper*DT*m[ARM_BEND]);
    bendImpulse(p+D_HIP+k,p+D_KNEE+k,p+D_ANKLE+k,lower*DT*m[KNEE_FLEX]);
    bendImpulse(p+D_KNEE+k,p+D_ANKLE+k,p+D_TOE+k,lower*DT*m[ANKLE_FLEX]);
    arm->moment+=upper*m[ARM_BEND];
    leg->moment+=lower*m[KNEE_FLEX];
}
static void muscleStep(Body *b,const DropScene *s,DropSample *f,BOOL rising){
    for(int arm=0;arm<2;arm++)for(int k=0;k<2;k++){
        int a=(arm?D_SHOULDER:D_HIP)+k,c=(arm?D_WRIST:D_ANKLE)+k;
        int j=(arm?D_ELBOW:D_KNEE)+k,end=(arm?D_HAND:D_TOE)+k;
        float force=f->pad[c].force+f->pad[end].force+.45f*f->pad[j].force;
        float support=force/(force+(arm?93.f:235.f));
        float goal=(arm?.42f:.27f)+f->guard*(arm?.72f:.64f);
        // Preserve the ballistic controller and its recorded landing
        // mark. On purchase, the pair can do work against the support.
        if(rising){
            Vec *g=b->rise.goal;
            goal=bendAngle(unit(sub(g[j],g[a])),unit(sub(g[c],g[j])));
        }
        contract(&f->joint[arm][k],b->node+a,b->node+j,b->node+c,arm,goal,
            support,f->guard,rising?b->rise.drive*(s->cue.routed?.36f:.55f):0,s->width);
    }
    if(s->cue.routed&&(s->entry.mass||rising||f->guard>0||f->field.bank[0].path[0].length))
        for(int k=0;k<2;k++)recruitChain(b,s,f,k,rising);
}
// Project a walk onto the falling links without treating the small
// difference in rest lengths as impact velocity. Preserve the measured
// change in shape, then solve for a common rigid translation and rotation
// that give exactly the incoming linear and angular momentum.
static void enterFall(Body *b,const DropScene *s,DropSample *f){
    const DropEntry *e=&s->entry;
    Node *p=b->node;
    float mass=0;
    b->aim=e->aim;
    for(int i=0;i<D_COUNT;i++){
        mass+=1/p[i].inv;p[i].p=e->point[i];
    }
    // The sole rolls around a toe or heel, whereas the collision rig
    // uses spheres. Only remove initial floor overlap. Reconcile the
    // two landmark conventions over time instead of moving a joint
    // several centimetres between the neighbouring rendered poses.
    for(int i=D_ANKLE;i<D_COUNT;i++)if(p[i].p.z<p[i].radius)p[i].p.z=p[i].radius;
    for(int j=0;j<b->count;j++){
        Rod *r=b->rod+j;
        r->entry=length(sub(p[r->a].p,p[r->b].p));
    }
    Vec centre={0},velocity={0};
    for(int i=0;i<D_COUNT;i++){
        p[i].inv*=mass/e->mass;
        float share=1/(p[i].inv*e->mass);
        centre=add(centre,mul(p[i].p,share));
        velocity=add(velocity,mul(e->velocity[i],share));
    }
    Vec ix={0},iy={0},iz={0},residual=e->spin;
    for(int i=0;i<D_COUNT;i++){
        Vec q=sub(p[i].p,centre),a=mul(q,1/p[i].inv);
        float d=dot(a,q);
        ix=add(ix,sub(vec(d,0,0),mul(a,q.x)));
        iy=add(iy,sub(vec(0,d,0),mul(a,q.y)));
        iz=add(iz,sub(vec(0,0,d),mul(a,q.z)));
        residual=sub(residual,cross(a,sub(e->velocity[i],velocity)));
    }
    float det=dot(ix,cross(iy,iz));
    Vec spin=mul(vec(dot(residual,cross(iy,iz)),dot(residual,cross(iz,ix)),
        dot(residual,cross(ix,iy))),1/clamp(det,.0001f,1.e9f));
    f->field=e->field;f->guard=e->alert;
    for(int i=0;i<D_COUNT;i++){
        Vec dv=add(sub(e->linear,velocity),cross(spin,sub(p[i].p,centre)));
        p[i].v=add(e->velocity[i],dv);p[i].old=sub(p[i].p,mul(p[i].v,DT));
        f->cloth[i].velocity=p[i].v;
    }
    finish(b,s,f,0);
    b->lag=e->lag;
    f->field=e->field;
    f->skinLag=0;
    for(int k=0;k<2;k++)for(int i=0;i<3;i++)
        f->skinLag=clamp(length(b->lag.side[k][i].skin),f->skinLag,.009f);
    for(int k=0;k<2;k++)if(e->load[k]>0){
        f->normal+=e->load[k];
        for(int i=D_ANKLE+k;i<D_COUNT;i+=2){
            f->pad[i].force=e->load[k]*(i<D_TOE?.68f:.32f);
            f->pad[i].normal=vec(0,0,1);f->contacts++;
        }
    }
}
static void step(Body *b,const DropScene *s,DropSample *f,int tick){
    const int start=DROP_HZ/4;
    Node *p=b->node;
    BOOL moving=s->entry.mass>0;
    if(moving&&!tick){enterFall(b,s,f);return;}
    if(!moving&&tick<=start){
        for(int i=0;i<D_COUNT;i++)p[i].old=p[i].p;
        muscleStep(b,s,f,FALSE);
        finish(b,s,f,tick);
        // Before the disturbance both planted feet support the weight.
        for(int i=0;i<D_COUNT;i++)f->normal+=9.81f/p[i].inv;
        f->contacts=4;
        for(int i=D_ANKLE;i<D_COUNT;i++){
            f->pad[i].normal=vec(0,0,1);
            f->pad[i].force=f->normal*(i<D_TOE?.34f:.16f);
        }
        return;
    }
    if(!moving&&tick==start+1){
        float speed=.94f+.51f*s->cue.level;
        for(int i=0;i<D_COUNT;i++){
            Node *n=p+i;
            float z=n->p.z/s->height;
            n->v=mul(b->aim,speed*z);
        }
    }
    float tilt=clamp(1-f->torso.up.z,0,1);
    f->guard=ease(tilt*7)*(1-ease((tilt-.74f)/.26f)*.85f);
    if(moving)f->guard+=(1-f->guard)*s->entry.alert*(1-ease(tick/(.58f*DROP_HZ)));
    int elapsed=tick-DROP_HZ*DROP_SECONDS;
    BOOL active=s->cue.rise&&elapsed>0&&directRise(&b->rise,s,f,elapsed);
    float shield=active?0:anticipate(b,s,f);
    f->guard+=shield*(1-f->guard);
    if(!active)reflex(b,&f->torso,f->guard);
    else driveRise(b,s,f);
    if(moving){
        braceWall(b,s,f,tick);
        if(!active)braceFloor(b,s,f);
    }
    muscleStep(b,s,f,active);
    for(int i=0;i<D_COUNT;i++){
        Node *n=p+i;
        n->transmitted=vec(0,0,0);n->onBox=0;
        n->old=n->p;
        n->v.z-=9.81f*DT;
        n->p=add(n->old,mul(n->v,DT*.9993f));
        environment(n,s,f->pad[i].skin);
        if(active)contact(n,s->friction);
    }
    spanContacts(b,s,f);
    float blend=moving?1-ease(tick/(.24f*DROP_HZ)):0;
    for(int pass=0;pass<18;pass++){
        for(int j=0;j<b->count;j++){
            Rod r=b->rod[pass&1?b->count-1-j:j];
            constrain(p+r.a,p+r.b,r.length+(r.entry-r.length)*blend,1);
        }
        if(!(pass&1))jointStops(b);
        for(int j=0;j<b->spans;j++)solveSpan(b,b->span+j,s->friction);
        for(int i=0;i<D_COUNT;i++)contact(p+i,s->friction);
    }
    finish(b,s,f,tick);
}

// Cache the actual fixed-step solution rather than advancing one arbitrary
// frame per call. Random seeks and the editor's alternate cameras agree.
const DropSample *dropAt(const DropScene *s,int tick){
    if(!s||(U32)s->count>OBJECTS||(U32)s->cue.direction>=DROP_DIRECTIONS||
       s->cue.level<1||s->cue.level>3||(U32)s->cue.rise>1||!(s->height>0&&s->width>0))return NULL;
    static DropScene key;
    static DropSample samples[DROP_HZ*(DROP_SECONDS+RISE_SECONDS)+1];
    static Body b;
    static int last=-1;
    int bytes=(int)(sizeof key-(OBJECTS-s->count)*sizeof(SolidBox));
    BOOL same=last>=0;
    for(int i=0;same&&i<bytes;i++)if(((const U8 *)&key)[i]!=((const U8 *)s)[i])same=FALSE;
    if(!same){
        key=*s;
        initBody(&b,s);
        last=-1;
    }
    tick=limit(tick,0,s->cue.rise?COUNT(samples)-1:DROP_HZ*DROP_SECONDS);
    while(last<tick){
        int i=++last;
        if(i)samples[i]=samples[i-1];else memset(samples,0,sizeof *samples);
        step(&b,s,samples+i,i);
    }
    return samples+tick;
}

// Contacts cannot repair a hand that has already gone through a
// thin panel on the walking frame. Reject the edit before publishing
// either beat. Sweep fingertips as well as the joint spheres.
BOOL movingClear(const DropScene *s,int fps){
    const DropEntry *e=&s->entry;
    const DropSample *a=dropAt(s,0);
    if(!a||e->mass<=0||s->friction<.14f)return FALSE;
    for(int i=0;i<D_COUNT;i++){
        Vec q=e->point[i],old=sub(q,mul(e->velocity[i],1.f/fps));
        float radius=a->pad[i].radius;
        for(int j=0;j<s->count;j++){
            Plane plane;
            const SolidBox *box=s->box+j;
            if(sweep(box,old,q,radius,&plane))return FALSE;
            if(i==D_HAND||i==D_HAND+1){
                Vec tip=add(q,mul(unit(sub(q,e->point[i-2])),.055f));
                if(sweep(box,q,tip,.013f,&plane))return FALSE;
            }
        }
    }
    int last=DROP_HZ*(DROP_SECONDS+RISE_SECONDS*s->cue.rise);
    if(!dropAt(s,last))return FALSE;
    for(int j=1;j<=last;j++){
        const DropSample *f=a+j;
        if(!(f->speed<16&&f->energy<2200&&f->palmWall[0]+f->palmWall[1]<4200))return FALSE;
    }
    return TRUE;
}
static BOOL chainTests(void){
    static DropScene s;
    static Body b;
    static DropSample f;
    memset(&f,0,sizeof f);
    s.height=1;s.width=.96f;s.friction=.67f;s.cue=(DropCue){DROP_FRONT,2,1,{0},1};
    initBody(&b,&s);
    for(int i=0;i<D_COUNT;i++)f.pos[i]=b.node[i].p;
    f.torso=trunk(b.node);f.guard=.8f;f.reach[1]=.9f;
    f.joint[0][1].activation[1]=.72f;f.joint[1][1].activation[1]=.88f;
    f.pad[D_HAND+1].force=164;f.pad[D_TOE+1].force=410;
    for(int j=0;j<50;j++){
        for(int i=0;i<D_COUNT;i++)b.node[i].v=vec(0,0,0);
        recruitChain(&b,&s,&f,1,FALSE);
    }
    Vec net={0},spin={0};float peak=0;
    for(int i=0;i<D_COUNT;i++){
        Node *n=b.node+i;
        Vec impulse=mul(n->v,1/n->inv);
        net=add(net,impulse);spin=add(spin,cross(n->p,impulse));
        peak=clamp(length(impulse),peak,10);
    }
    if(!(peak>.001f&&length(net)<.00001f&&length(spin)<.00001f&&
         length(b.node[D_TOE+1].v)>.0001f&&length(b.node[D_WRIST+1].v)>.0001f))return FALSE;
    const DropSample *start=dropAt(&s,DROP_HZ);
    const DropSample *end=dropAt(&s,7*DROP_HZ);
    float triceps=0,quad=0,travel=0;
    for(const DropSample *q=start+1;q<=end;q++){
        const TensilePath *p=q->field.bank[1].path;
        triceps=clamp(p[LONG_TRICEPS].force,triceps,5000);
        quad=clamp(p[VASTI].force,quad,5000);
        float shift=p[HAMSTRINGS].length-start->field.bank[1].path[HAMSTRINGS].length;
        travel=clamp(shift<0?-shift:shift,travel,1);
        for(int i=0;i<PATH_COUNT;i++)if(!(p[i].length>0&&p[i].force>=0&&p[i].force<5000&&
             p[i].belly>=0&&p[i].belly<=1))return FALSE;
    }
    WCHAR line[160];
    wsprintfW(line,L"Recruit peak triceps %d N vasti %d N hamstring travel %d mm, net %d nNs spin %d nNms\r\n",
        (int)triceps,(int)quad,(int)(1000*travel),(int)(1e9f*length(net)),(int)(1e9f*length(spin)));logLine(line);
    return triceps>60&&quad>90&&travel>.01f;
}
static BOOL contractionTests(void){
    for(int arm=0;arm<2;arm++)for(int side=0;side<2;side++){
        Node p[3]={0};
        p[0].p=vec(-.03f,.08f,.41f);p[0].inv=.15f;
        p[1].p=vec(.01f,0,.09f);p[1].inv=.45f;
        p[2].p=vec(.07f,.18f,-.11f);p[2].inv=1;
        JointDrive m={0};
        float onset=0;
        for(int i=0;i<70;i++){
            for(int j=0;j<3;j++)p[j].v=vec(0,0,0);
            contract(&m,p,p+1,p+2,arm,side?0.f:2.f,0,0,1,1);
            if(!i)onset=m.force[side];
        }
        Vec net={0},spin={0};
        for(int i=0;i<3;i++){
            Vec impulse=mul(p[i].v,1/p[i].inv);
            net=add(net,impulse);spin=add(spin,cross(p[i].p,impulse));
        }
        if(!(onset>0&&m.force[side]>10*onset&&m.force[side]>220&&m.force[1-side]<70&&m.moment*(side?-1:1)>3&&
             length(net)<.00001f&&length(spin)<.00001f))return FALSE;
        float load=m.force[side];
        for(int i=0;i<100;i++){
            for(int j=0;j<3;j++)p[j].v=vec(0,0,0);
            contract(&m,p,p+1,p+2,arm,m.bend,0,0,0,1);
        }
        if(m.force[side]>.21f*load)return FALSE;
    }
    return TRUE;
}
BOOL dropTests(void){
    if(!contractionTests()||!chainTests())return FALSE;
    static DropScene s;
    memset(&s,0,sizeof s);
    s.height=s.width=1;s.friction=.67f;s.cue=(DropCue){0,3};
    Plane hit;
    SolidBox obstacle={.half={.008f,.33f,.51f},.c=1};
    if(!sweep(&obstacle,vec(-1,0,0),vec(1,0,0),.065f,&hit)||hit.n.x>-.999f)return FALSE;
    if(sweep(&obstacle,vec(-1,.42f,0),vec(1,.42f,0),.065f,&hit))return FALSE;
    SolidBox rotated=obstacle;
    rotated.c=.6f;rotated.s=.8f;
    if(!sweep(&rotated,vec(-.6f,-.8f,0),vec(.6f,.8f,0),.03f,&hit)||
       dot(hit.n,vec(-.6f,-.8f,0))<.999f)return FALSE;
    BOOL ok=TRUE;
    for(int d=0;d<5;d++){
        s.cue.direction=d%4;
        if(d==4){
            s.count=1;s.box[0]=(SolidBox){.centre={0,1.04f,.48f},.half={.87f,.02f,.48f},.c=1};
        }
        float peak=0,min=1,speed=0,err=0;
        int points=0,wall=0,mask=0,handSupport=0;
        const DropSample *rest=dropAt(&s,0),*f=rest;
        for(int i=1;i<=DROP_SECONDS*DROP_HZ;i++){
            const DropSample *lastFrame=f;
            f=dropAt(&s,i);
            if(f->contacts>points)points=f->contacts;
            if(f->blocks){
                wall++;
                if(f->pad[D_HAND].force>0&&f->pad[D_HAND+1].force>0)handSupport++;
            }
            if(f->speed>speed)speed=f->speed;
            for(int j=0;j<D_COUNT;j++){
                const Cushion *q=f->pad+j;
                float gap=f->pos[j].z-q->radius+(lastFrame->pad[j].skin);
                if(gap<min)min=gap;
                if(q->skin>peak)peak=q->skin;
                if(q->force>0)mask|=1<<j;
                if(!(gap>=-.00001f&&gap<10&&q->skin>=0&&q->skin<.04f))ok=FALSE;
            }
            for(int k=0;k<2;k++){
                float miss=length(sub(f->pos[D_KNEE+k],f->pos[D_HIP+k]))-
                    length(sub(rest->pos[D_KNEE+k],rest->pos[D_HIP+k]));
                if(miss<0)miss=-miss;
                if(miss>err)err=miss;
            }
        }
        WCHAR msg[220];
        wsprintfW(msg,L"Drop %d: head %d hip %d travel %d peak/end speed %d/%d mm/s contacts %d bits %05X wall %d skin %d um gap %d um bone %d um\r\n",
            d,(int)(f->pos[D_HEAD].z*1000),(int)(f->pos[0].z*1000),(int)(f->travel*1000),(int)(speed*1000),
            (int)(f->speed*1000),points,mask,wall,(int)(peak*1000000),(int)(min*1000000),(int)(err*1000000));
        logLine(msg);
        if(d<4&&(f->pos[D_HEAD].z>.45f||f->travel<.45f||f->speed>.20f))ok=FALSE;
        if(err>.002f||speed>14||min<-.00001f)ok=FALSE;
        U32 stamp=digest(f,sizeof *f);
        dropAt(&s,81);
        if(digest(dropAt(&s,DROP_HZ*DROP_SECONDS),sizeof *f)!=stamp)ok=FALSE;
        if(points<4||peak<.002f||(d==4&&(!wall||!handSupport||f->pos[D_HEAD].z<.8f)))ok=FALSE;
        if(d==4){
            s.count=0;
            const DropSample *free=dropAt(&s,DROP_HZ*DROP_SECONDS);
            if(free->pos[D_HEAD].z>.45f||free->blocks||digest(free,sizeof *free)==stamp)ok=FALSE;
        }
    }
    float maxSpeed=0;
    for(int d=0;d<4;d++)for(int grip=0;grip<2;grip++)for(int build=0;build<3;build++)for(int level=1;level<=3;level++){
        s.cue=(DropCue){d,level};s.friction=grip?.058f:.72f;
        s.width=.85f+.14f*build;s.height=1.07f-.08f*build;
        for(int tick=0;tick<=720;tick++){
            const DropSample *f=dropAt(&s,tick);
            if(!(f->speed<16&&f->energy<3500)){
                WCHAR warning[140];
                wsprintfW(warning,L"Unstable fall direction %d grip %d build %d level %d tick %d velocity %d\r\n",
                    d,grip,build,level,tick,(int)(1000*f->speed));logLine(warning);
                ok=FALSE;break;
            }
            if(f->speed>maxSpeed)maxSpeed=f->speed;
        }
    }
    WCHAR peakNote[100];
    wsprintfW(peakNote,L"72 impact trials, peak speed %d mm/s\r\n",(int)(1000*maxSpeed));
    logLine(peakNote);
    return ok;
}
static BOOL riseTrials(int routed){
    static DropScene s;
    BOOL ok=TRUE;
    const int end=DROP_HZ*(DROP_SECONDS+RISE_SECONDS);
    int paths[RISE_WAIT+1]={0},passed=0;
    float worst=0,error=0,highest=0,peak[2]={0};
    for(int i=0;i<37;i++){
        int d=i%4,build=(i/4)%3;
        memset(&s,0,sizeof s);
        s.height=1.07f-.08f*build;s.width=.85f+.14f*build;s.friction=.72f;s.cue=(DropCue){d,1+i/12,1};
        if(i==36){
            s.height=s.width=1;s.cue=(DropCue){0,3,1};
            s.count=1;s.box[0]=(SolidBox){.centre={0,1.04f,.48f},.half={.87f,.02f,.48f},.c=1};
        }
        s.cue.routed=routed;
        const DropSample *f=dropAt(&s,DROP_HZ*DROP_SECONDS);
        float weight=dropAt(&s,0)->normal;
        int loaded=0,phase=0;
        for(int j=DROP_HZ*DROP_SECONDS+1;j<=end;j++){
            const DropSample *prev=f;
            f=dropAt(&s,j);
            if(f->phase<phase||!(f->speed<12&&f->energy<2200))ok=FALSE;
            if(f->speed>highest)highest=f->speed;
            phase=f->phase;
            for(int arm=0;arm<2;arm++)for(int k=0;k<2;k++){
                float v=f->joint[arm][k].moment;
                if(!(v>-100&&v<100))ok=FALSE;
                if(v*v>peak[arm]*peak[arm])peak[arm]=v;
            }
            if(f->pad[D_HAND].force+f->pad[D_HAND+1].force+f->pad[D_WRIST].force+f->pad[D_WRIST+1].force>5)loaded++;
            for(int k=0;k<D_COUNT;k++){
                float z=f->pos[k].z-f->pad[k].radius+prev->pad[k].skin;
                if(!(z>=-.00001f&&z<3))ok=FALSE;
            }
        }
        paths[f->strategy]++;
        float rel=f->normal/weight-1;
        if(rel<0)rel=-rel;
        if(rel>error)error=rel;
        if(f->speed>worst)worst=f->speed;
        if(f->phase!=RISE_BALANCE||!loaded||f->torso.up.z<.99f||f->pos[D_HEAD].z<1.59f*s.height||
           f->speed>.20f||rel>.12f||!f->pad[D_ANKLE].force||!f->pad[D_ANKLE+1].force){
            WCHAR msg[180];
            wsprintfW(msg,L"Trial %d path %d phase %d head %d speed %d force %d/%d palms %d\r\n",
                i,f->strategy,f->phase,(int)(1000*f->pos[D_HEAD].z),(int)(1000*f->speed),(int)f->normal,(int)weight,loaded);
            logLine(msg);ok=FALSE;
        }else passed++;
        U32 stamp=digest(f,sizeof *f);
        dropAt(&s,411);
        if(digest(dropAt(&s,end),sizeof *f)!=stamp)ok=FALSE;
    }
    s.count=0;s.friction=.058f;
    if(dropAt(&s,end)->strategy!=RISE_WAIT)return FALSE;
    WCHAR msg[180];
    wsprintfW(msg,L"Rise %d/37 prone %d supine %d braced %d peak/end %d/%d mm/s max support error %d permille\r\n",
        passed,paths[RISE_PRONE],paths[RISE_SEATED],paths[RISE_BRACED],(int)(highest*1000),(int)(worst*1000),(int)(error*1000));
    logLine(msg);
    wsprintfW(msg,L"Internal couples: knee/elbow peak %d/%d mNm\r\n",(int)(peak[0]*1000),(int)(peak[1]*1000));
    logLine(msg);
    return ok&&peak[0]*peak[0]>1&&peak[1]*peak[1]>1&&paths[RISE_PRONE]&&paths[RISE_SEATED]&&paths[RISE_BRACED];
}
BOOL riseTests(void){return riseTrials(0)&&riseTrials(1);}
