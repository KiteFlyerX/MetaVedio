#include "anatomy.h"

// Map a rest segment onto the corresponding pair of film joints.
// Preserve its two transverse radii, changing length only along the shaft.
typedef struct {Vec origin,x,y,z;} Frame;
typedef struct {Frame rest,posed;} Link;
typedef struct {
    Link upper,lower,end;
    float height,width;
    BOOL leg;
    Frame chest;
    const Shoulder *shoulder;
} Chain;

static Frame frameAt(Vec origin,Vec axis,Vec side){
    Vec z=unit(axis),y=cross(z,side);
    if(dot(y,y)<.00001f)y=cross(z,vec(0,1,0));
    y=unit(y);
    return (Frame){origin,cross(y,z),y,z};
}
static Link linkBetween(Vec from,Vec to,Vec a,Vec b,Vec side,BOOL stretch){
    Vec original=sub(to,from),goal=sub(b,a);
    Frame rest=frameAt(from,original,vec(1,0,0));
    Frame now=frameAt(a,goal,side);
    if(stretch)now.z=mul(now.z,root(dot(goal,goal)/dot(original,original)));
    return (Link){rest,now};
}
static Vec alignPoint(const Link *link,Vec p){
    const Frame *a=&link->rest,*b=&link->posed;
    Vec d=sub(p,a->origin);
    return add(b->origin,add(mul(b->x,dot(d,a->x)),
        add(mul(b->y,dot(d,a->y)),mul(b->z,dot(d,a->z)))));
}
static Vec heading(const StudyPose *pose,Vec v){
    float c=pose->trunk.cs,s=pose->trunk.sn;
    return vec(c*v.x-s*v.y,s*v.x+c*v.y,v.z);
}
static Vec hingeAxis(const StudyPose *pose,Vec a,Vec mid,Vec b,BOOL leg){
    Vec side=heading(pose,pose->trunk.drop->sample->torso.right);
    Vec x=cross(unit(sub(mid,a)),unit(sub(b,mid)));
    if(leg)x=mul(x,-1);
    // A near-straight arm has no reliable cross product. Fade back to
    // the thorax rather than snapping to a world-aligned bend plane.
    if(dot(x,side)<0)x=mul(x,-1);
    return unit(add(x,mul(side,.18f)));
}
static Chain links(const StudyPose *pose,int j,BOOL leg){
    float sign=j?1.f:-1.f,w=pose->width,h=pose->height,x=sign*w;
    Chain chain={0};
    chain.leg=leg;chain.height=h;chain.width=w;
    if(leg){
        const LegPose *a=&pose->motion.leg[j];
        // Attach the upper fibres to the pelvic ring, independently
        // of the thigh rotation. The hip line carries roll as well as yaw.
        Vec across=unit(sub(pose->motion.leg[1].hip,pose->motion.leg[0].hip));
        Vec forward=unit(vec(-across.y,across.x,0));
        chain.chest=(Frame){a->hip,across,forward,cross(across,forward)};
        Vec hip=vec(.082f*x,0,.916f*h),knee=vec(.091f*x,.006f*w,.512f*h);
        Vec ankle=vec(.110f*x,0,.077f*h);
        Vec lateral=turn(vec(1,0,0),.42f*a->yaw);
        if(pose->trunk.drop)lateral=hingeAxis(pose,a->hip,a->knee,a->ankle,TRUE);
        chain.upper=linkBetween(hip,knee,a->hip,a->knee,lateral,TRUE);
        chain.lower=linkBetween(knee,ankle,a->knee,a->ankle,lateral,TRUE);
        // Roll the heel and forefoot with the shoe about its sole origin.
        Frame level=frameAt(vec(.110f*x,0,0),vec(0,0,1),vec(1,0,0));
        Vec axis=turn(vec(0,-sine(a->pitch),cosine(a->pitch)),a->yaw);
        chain.end=(Link){level,frameAt(a->sole,axis,turn(level.x,a->yaw))};
        if(pose->trunk.drop){
            const Axes *axes=pose->trunk.drop->sample->shoe+j;
            chain.end.posed=(Frame){a->sole,heading(pose,axes->right),heading(pose,axes->front),heading(pose,axes->up)};
        }
    }else{
        const ArmJoints *a=&pose->arm[j];
        Vec shoulder=vec(.175f*x,0,1.390f*h),elbow=vec(.238f*x,0,1.086f*h);
        Vec wrist=vec(.291f*x,.003f*w,.808f*h);
        Vec side=vec(pose->trunk.cs,pose->trunk.sn,0);
        if(pose->trunk.drop)side=hingeAxis(pose,a->shoulder,a->elbow,a->wrist,FALSE);
        chain.upper=linkBetween(shoulder,elbow,a->shoulder,a->elbow,side,TRUE);
        chain.lower=linkBetween(elbow,wrist,a->elbow,a->wrist,side,TRUE);
        chain.end=linkBetween(wrist,sub(wrist,vec(0,0,.066f)),a->wrist,a->palm,side,FALSE);
        if(pose->motion.fold&&pose->patch[j].out.z==1){
            // The contact point is below the wrist. Recover the finger
            // axis from the metacarpals instead of aiming through the floor.
            const ContactPatch *p=pose->patch+j;
            Vec handAxis=unit(sub(p->pads[1][2],p->pads[1][0]));
            float t=clamp((.16f-a->wrist.z)*8,0,1);
            Frame *end=&chain.end.posed;
            Vec lateral=unit(add(mul(side,.47f),vec(0,0,-.88f*sign)));
            *end=frameAt(a->wrist,mixV(end->z,handAxis,t),mixV(side,lateral,t));
        }
        // The deltoid spans two frames. Its origin moves with the
        // thorax, not with the arm swinging under that shoulder.
        Rig trunk=pose->trunk;
        Vec origin=world(&trunk,vec(0,0,0));
        chain.chest=(Frame){origin,sub(world(&trunk,vec(1,0,0)),origin),
            sub(world(&trunk,vec(0,1,0)),origin),sub(world(&trunk,vec(0,0,1)),origin)};
        chain.shoulder=pose->shoulder+j;
        float wave=j?pose->trunk.greeting:0,lap=pose->trunk.seated*(1-wave);
        float roll=sign*(1.38f*lap+1.15f*wave);
        Frame *hand=&chain.end.posed;
        hand->x=add(mul(hand->x,cosine(roll)),mul(hand->y,sine(roll)));
        hand->y=cross(hand->z,hand->x);
    }
    return chain;
}
static float blend(float t){
    t=clamp(t,0,1);
    return t*t*(3-2*t);
}
static Vec shoulderFibre(const Chain *chain,Vec p,float t){
    float side=chain->upper.rest.origin.x<0?-1.f:1.f;
    Vec rest=vec(p.x/chain->width,p.y/chain->width,p.z/chain->height);
    Vec anchor=scapulaPoint(chain->shoulder,side,rest);
    const Frame *chest=&chain->chest;
    Vec proximal=add(chest->origin,add(mul(chest->x,anchor.x),
        add(mul(chest->y,anchor.y),mul(chest->z,anchor.z))));
    // The bundle turns onto the upper arm before the common tendon.
    // Its cross-section was already driven by deltoidScale in skeleton.c.
    return mixV(proximal,alignPoint(&chain->upper,p),blend((t-.045f)/.61f));
}
static Vec deform(const Chain *chain,int part,Vec p,float along){
    if(part==1)return alignPoint(&chain->upper,p);
    if(part==2)return alignPoint(&chain->lower,p);
    if(part==3)return alignPoint(&chain->end,p);
    if(part==6)return shoulderFibre(chain,p,along);
    if(part==4){
        // Keep the patella on the outside of the knee as it flexes.
        Vec d=sub(p,chain->lower.rest.origin);
        Vec a=unit(chain->upper.posed.z),b=unit(chain->lower.posed.z);
        float flex=clamp(.5f-.5f*dot(a,b),0,1);
        Frame knee=frameAt(chain->lower.posed.origin,add(a,b),chain->lower.posed.x);
        Vec anterior=unit(sub(sub(a,b),mul(knee.y,.34f*(1-flex))));
        // Slide down the trochlear groove as the femur rolls back.
        float travel=.033f*flex*chain->height-d.z;
        return add(knee.origin,add(mul(knee.x,d.x),add(mul(anterior,d.y),mul(knee.z,travel))));
    }
    // Skin continuous muscle fibres across the flexion crease. The
    // upper gluteal attachment follows the pelvis when the thigh lifts.
    float z=p.z/chain->height;
    float t=blend(((chain->leg?.571f:1.142f)-z)/.116f);
    Vec upper=alignPoint(&chain->upper,p);
    if(part==7&&along<.33f){
        // The two long heads originate on the scapula, pass the
        // humerus and insert beyond the elbow on the forearm.
        Vec anchor=shoulderFibre(chain,p,0);
        upper=mixV(anchor,upper,blend(along/.33f));
    }
    if(chain->leg&&z>.824f){
        Vec d=sub(p,chain->upper.rest.origin);
        const Frame *f=&chain->chest;
        Vec pelvic=add(f->origin,add(mul(f->x,d.x),add(mul(f->y,d.y),mul(f->z,d.z))));
        upper=mixV(upper,pelvic,blend((z-.824f)/.127f));
    }
    Vec q=mixV(upper,alignPoint(&chain->lower,p),t);
    if(chain->leg&&z<.139f)
        q=mixV(q,alignPoint(&chain->end,p),blend((.139f-z)/.090f));
    return q;
}

// Loaded muscles are swept around an already posed centreline. Return
// to the same unscaled millimetres used by the anatomical sweep so that
// pose and rest volumes share one final actor-scale determinant.
Vec bundlePoint(const StudyPose *pose,int part,float side,BOOL leg,Vec point,float t){
    Chain chain=links(pose,side>0,leg);
    float w=.001f*pose->width,h=.001f*pose->height;
    Vec p=vec(point.x*w,point.y*w,point.z*h);
    Vec q=deform(&chain,part,p,t);
    return vec(q.x/w,q.y/w,q.z/h);
}

// Solid meshes contain separate vertex copies. Weld only the shading
// normals at shared rest positions, never surfaces merely touching after
// flexion. The temporary table is local to the selected inspection layer.
typedef struct {int x,y,z,link,next;Vec sum;} Smooth;
enum { BUCKETS=2048 };
static int collect(Smooth *nodes,int *heads,int *used,Vec p,int link,Vec normal){
    int x=(int)(p.x*100000),y=(int)(p.y*100000),z=(int)(p.z*100000);
    int slot=(int)(((U32)x*73856093u^(U32)y*19349663u^(U32)z*83492791u)&(BUCKETS-1));
    int i=heads[slot];
    for(;i;i=nodes[i].next){
        Smooth *s=nodes+i;
        if(x==s->x&&y==s->y&&z==s->z&&link==s->link){
            s->sum=add(s->sum,normal);
            return i;
        }
    }
    i=++*used;
    nodes[i]=(Smooth){x,y,z,link,heads[slot],normal};
    heads[slot]=i;
    return i;
}
void poseLimbs(Mesh *mesh,int id,const StudyPose *pose,Vec offset){
    if((pose->motion.load.kind||pose->motion.driven||pose->hasField)&&(id==ARM_MUSCLE||id==LEG_MUSCLE))return;
    BOOL leg=id==LEG_BONES||id==LEG_MUSCLE;
    if((!leg&&id!=ARM_BONES&&id!=ARM_MUSCLE)||!mesh->count)return;
    Chain both[]={links(pose,0,leg),links(pose,1,leg)};
    int used=0;
    int *heads=allocate(BUCKETS*sizeof(int)+(3*(SIZE_T)mesh->count+1)*sizeof(Smooth));
    Smooth *nodes=(Smooth *)(heads+BUCKETS);
    for(int i=0;i<mesh->count;i++){
        Facet *f=mesh->faces+i;
        int link=(int)f->a.u,part=link<0?-link:link;
        const Chain *chain=&both[link>0];
        Vertex *v[]={&f->a,&f->b,&f->c};
        Vec p[3];
        for(int k=0;k<3;k++){
            p[k]=sub(v[k]->p,offset);
            v[k]->p=add(deform(chain,part,p[k],v[k]->v),offset);
        }
        Vec n=unit(cross(sub(f->b.p,f->a.p),sub(f->c.p,f->a.p)));
        for(int k=0;k<3;k++)v[k]->v=(float)collect(nodes,heads,&used,p[k],link,n);
    }
    for(int i=0;i<mesh->count;i++){
        Facet *f=mesh->faces+i;
        Vertex *v[]={&f->a,&f->b,&f->c};
        for(int k=0;k<3;k++){
            Vertex *a=v[k];
            Vec n=unit(nodes[(int)a->v].sum);
            a->light=dot(n,pose->trunk.light)+.13f*n.z;
            a->v=0;
        }
    }
    release(heads);
}
