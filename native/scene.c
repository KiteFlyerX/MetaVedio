#include "skid.h"
#include "anatomy.h"
#include "cargo.h"
#include "slip.h"
#include "team.h"
#include "motion.h"
#include "forward.h"
#include "walk.h"
#include "life.h"
#include "grip.h"

// Both the actor and the exploded anatomy viewer write the same scratch
// mesh. Budget for the high-detail jaw, neck and hair in the same pass.
enum { BATCH=64, MOVING_FACETS=2560*BATCH };
static void reserveMesh(Mesh *mesh,int capacity){
    if(mesh->capacity)return;
    mesh->capacity=capacity;
    mesh->faces=allocate(sizeof(Facet)*(SIZE_T)capacity);
    mesh->bounds=allocate(sizeof(Bounds)*(SIZE_T)(capacity/BATCH));
}
static void extend(Bounds *b,Vec p){
    if(p.x<b->lo.x)b->lo.x=p.x;
    if(p.y<b->lo.y)b->lo.y=p.y;
    if(p.z<b->lo.z)b->lo.z=p.z;
    if(p.x>b->hi.x)b->hi.x=p.x;
    if(p.y>b->hi.y)b->hi.y=p.y;
    if(p.z>b->hi.z)b->hi.z=p.z;
}
void emit(Rig *r,Vertex a,Vertex b,Vertex c,U32 color,int mat){
    Mesh *m=r->mesh;
    if(m->count>=m->capacity)ExitProcess(ERROR_BUFFER_OVERFLOW);
    Bounds *bounds=&m->bounds[m->count/BATCH];
    if(m->count%BATCH==0)bounds->lo=bounds->hi=a.p;
    else extend(bounds,a.p);
    extend(bounds,b.p);extend(bounds,c.p);
    m->faces[m->count++]=(Facet){a,b,c,color|(r->person?PERSON:0),mat};
}
void quad(Rig *r,Vec a,Vec b,Vec c,Vec d,U32 color,int mat,float u,float v){
    a=world(r,a);b=world(r,b);c=world(r,c);d=world(r,d);
    float k=sunTerm(r,unit(cross(sub(b,a),sub(d,a))));
    Vertex p={a,0,0,k},q={b,u,0,k},m={c,u,v,k},n={d,0,v,k};
    emit(r,p,q,m,color,mat);emit(r,p,m,n,color,mat);
}
static __declspec(noinline) void wetFilm(Rig *r,const Object *o){
    // A thin, darker film with broken glints across the
    // same rectangle used by the heel and forefoot probes.
    float z=.002f/o->size.z;
    U32 film=mixColor(o->color,0x3a585f,155)|METAL;
    quad(r,vec(-.5f,-.5f,z),vec(.5f,-.5f,z),vec(.5f,.5f,z),vec(-.5f,.5f,z),film,STONE,1,1);
    for(int j=0;j<14;j++){
        float x=.37f*sine(43.f*j),y=.47f*cosine(19.41f*j);
        float dx=.018f+.08f*sine(9.1f*j)*sine(9.1f*j),dy=.004f;
        float top=z*1.12f;
        quad(r,vec(x-dx,y,top),vec(x+dx,y-dy,top),vec(x+dx*.3f,y+dy,top),vec(x-dx*.8f,y+dy,top),
            0x9caeae|METAL,SOLID,0,0);
    }
}
void box(Rig *r,Vec center,Vec size,U32 color,int mat){
    Vec v[8];
    for(int i=0;i<8;i++)
        v[i]=add(center,vec(i&1?size.x/2:-size.x/2,i&2?size.y/2:-size.y/2,i&4?size.z/2:-size.z/2));
    static const int corners[6][4]={{0,1,5,4},{1,3,7,5},{3,2,6,7},{2,0,4,6},{4,5,7,6},{2,3,1,0}};
    for(int i=0;i<6;i++){
        const int *f=corners[i];
        float u=i%2?size.y:size.x;
        quad(r,v[f[0]],v[f[1]],v[f[2]],v[f[3]],color,mat,u*.35f,(i>=4?size.y:size.z)*.35f);
    }
}
// Dressed stone course and cap kept inside the same physical panel.
// The broad faces line up with the contact solver's two support planes.
static void parapet(Rig *r,const Object *o){
    float h=o->size.z,w=o->size.y;
    int rows=limit((int)(h/.255f),2,12),columns=limit((int)(w/.55f),2,22);
    float joint=.007f/w,grout=.008f/h,cap=.094f/h;
    U32 stone=o->color;
    box(r,vec(0,0,.5f),vec(.94f,.998f,.997f),mixColor(stone,0x302d28,134),STONE);
    for(int i=0;i<=rows;i++){
        BOOL top=i==rows;
        float step=(1-cap)/rows,z=top?1-cap/2:step*(i+.5f);
        float height=(top?cap:step)-grout;
        float start=-.5f;
        for(int j=0;j<=columns&&start<.4999f;j++){
            float stop=clamp(-.5f+(j+1-(i%2?.48f:0))/columns,-.5f,.5f);
            float noise=sine(i*93.48f+j*73.16f);
            U32 tone=mixColor(stone,top?0xf6eee1:i==0?0x605847:noise>0?0xfff0cf:0x646060,
                top?86:i==0?68:15+(int)(23*noise*noise));
            box(r,vec(0,.5f*(start+stop),z),vec(1,stop-start-joint,height),tone,top?PAVER:STONE);
            start=stop;
        }
    }
}
// Axially tapered tubes with separate cap normals, also used for thin curved details.
void rod(Rig *r,Vec a,Vec b,float ra,float rb,U32 color,int mat,int sides){
    Vec axis=sub(b,a),n=unit(axis);
    Vec u=unit(cross(n,n.z>.95f||n.z<-.95f?vec(0,1,0):vec(0,0,1)));
    Vec v=cross(n,u);
    float length=root(dot(axis,axis));
    if(length<.00001f)return;
    Vertex bottom=sample(r,a,mul(n,-1),0,0),top=sample(r,b,n,0,0);
    Vertex prevA={0},prevB={0};
    for(int j=0;j<=sides;j++){
        float t=(float)j/(float)sides;
        Vec d=add(mul(u,cosine(2*PI*t)),mul(v,sine(2*PI*t)));
        Vec norm=unit(add(d,mul(n,(ra-rb)/length)));
        Vertex p=sample(r,add(a,mul(d,ra)),norm,t*ra*3,0);
        Vertex q=sample(r,add(b,mul(d,rb)),norm,t*ra*3,length*.55f);
        if(j){
            emit(r,prevA,p,q,color,mat);emit(r,prevA,q,prevB,color,mat);
            if(sides>=8){
                Vertex x=p,y=q;
                x.light=prevA.light=bottom.light;y.light=prevB.light=top.light;
                emit(r,bottom,x,prevA,color,SOLID);emit(r,top,prevB,y,color,SOLID);
            }
        }
        prevA=p;prevB=q;
    }
}
void oval(Rig *r,Vec center,Vec radii,U32 color,int mat,int sides,int rows){
    Vertex ring[33];
    sides=limit(sides,4,32);
    for(int i=0;i<=rows;i++){
        float v=(float)i/(float)rows,lat=PI*(v-.5f);
        float s=sine(lat),c=cosine(lat);
        Vertex prev={0},last={0};
        for(int j=0;j<=sides;j++){
            float u=(float)j/(float)sides;
            Vec d=vec(c*cosine(2*PI*u),c*sine(2*PI*u),s);
            Vec offset=vec(d.x*radii.x,d.y*radii.y,d.z*radii.z);
            Vec norm=vec(d.x/radii.x,d.y/radii.y,d.z/radii.z);
            Vertex p=sample(r,add(center,offset),norm,u*radii.x*4,v*radii.z*2);
            if(i&&j){
                if(i>1)emit(r,last,ring[j],p,color,mat);
                if(i<rows)emit(r,last,p,prev,color,mat);
            }
            if(i)last=ring[j];
            ring[j]=p;prev=p;
        }
    }
}
static BOOL outside(Bounds b,Vec eye,Vec plane){
    Vec v=vec(plane.x>0?b.hi.x:b.lo.x,plane.y>0?b.hi.y:b.lo.y,plane.z>0?b.hi.z:b.lo.z);
    return dot(sub(v,eye),plane)<0;
}
static void submit(Surface *s,const Mesh *mesh){
    Vec x=mul(s->forward,.5f*(float)s->w/s->focal),y=mul(s->forward,.5f*(float)s->h/s->focal);
    for(int i=0;i<mesh->count;i+=BATCH){
        Bounds b=mesh->bounds[i/BATCH];
        int end=minI(i+BATCH,mesh->count);
        if(outside(b,s->eye,add(x,s->right))||outside(b,s->eye,sub(x,s->right))||
           outside(b,s->eye,add(y,s->up))||outside(b,s->eye,sub(y,s->up))){
            s->triangles+=end-i;continue;
        }
        for(int j=i;j<end;j++){
            const Facet *t=&mesh->faces[j];
            triangle(s,t->a,t->b,t->c,t->color,t->material);
        }
    }
}
static Rig rigFor(Surface *s,Mesh *mesh,const Object *o,Pose a){
    float radians=a.angle*DEG;
    Rig r={mesh,a.position,o->size,s->light,cosine(radians),sine(radians),0,s->eye,o->type==ACTOR,s->night};
    return r;
}
static BOOL same(Vec a,Vec b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
// Reconstruct the neck pivot rather than accelerating the hair directly
// from an actor's floor marker. Coordinates here are actor-local metres.
static Vec hairPivot(const Project *p,int i,int f,const Object *o,Pose pose,float seat,float cushion,float *gaitTwist){
    const Shape *shape=&p->profiles[i].shape;
    float height=shape->height?shape->height/180.f:(o->appearance?.949f:1);
    float zScale=height*o->size.z;
    float time=(float)f/p->fps;
    float width=shape->build?.0096f*shape->build:(o->appearance?.91f:1);
    const Beat *beat=speakingAt(p,f);
    const Route *route=beat?p->routes+(beat-p->drama.beats):NULL;
    BodyMotion move=bodyMotion(o,pose,beat,route,f,p->fps,width,height,seat,cushion);
    Vec center=move.center;
    float wave=beat&&beat->actor==o->id?reachAt(beat,(float)f):0;
    float lean=move.lean-.022f*wave,twist=move.twist+.067f*wave;
    float breath=sine(1.64f*time+o->appearance);
    lean+=seat*((o->appearance?.067f:.115f)+.012f*breath);
    float scale=1/root(1+lean*lean);
    float neck=.578f+.003f*breath;
    float lateral=neck*sine(move.roll);
    neck*=cosine(move.roll);
    float forward=(.032f+lean*neck)*scale;
    *gaitTwist=.27f*twist+move.neckYaw;
    return vec((center.x+lateral*cosine(twist)-forward*sine(twist))*o->size.x,
        (center.y+lateral*sine(twist)+forward*cosine(twist))*o->size.y,
        (center.z+(neck-.032f*lean)*scale)*zScale);
}
// Bounded replay, with two coupled modes per guide. The part near the
// ear is stiff and moves first. The free ends follow and settle later.
static __declspec(noinline) void lockMotion(Rig *r,const Project *p,int i,Pose now,int frame){
    const Object *o=p->obj+i;
    int fps=maxI(1,p->fps);
    int historyFrames=r->makeup&&r->makeup->cropped?(fps+1)/2:2*fps;
    int start=maxI(0,frame-historyFrames);
    int substeps=(120+fps-1)/fps;
    float dt=1.f/(fps*substeps);
    Vec velocity[3]={{0}},midSpeed[3]={{0}},prior={0},last={0};
    float spin[3]={0},midSpin[3]={0},priorSpin=0,lastYaw=0;
    const LifeSample *history=lifeTrack(p,i);
    for(int f=start;f<=frame;f++){
        Object body;
        Pose pose=stagePose(p,o,f,&body);
        float cushion=0;
        float seat=sittingAt(p,o->id,f,&cushion);
        float time=(float)f/fps,twist;
        Vec pivot=hairPivot(p,i,f,&body,pose,seat,cushion,&twist);
        Vec origin=add(turn(sub(pose.position,now.position),-now.angle),turn(pivot,pose.angle-now.angle));
        float yaw=(pose.angle-now.angle)*DEG+.045f*sine(time*1.81f)+twist;
        const LifeSample *life=history+limit(f,0,p->frames-1);
        if(life->falling||life->held){
            origin=turn(sub(life->neck,now.position),-now.angle);
            yaw=(life->heading-now.angle)*DEG;
        }else if(p->drama.count)yaw+=focusYaw(p,i,f,pose);
        Vec speed=mul(sub(origin,last),(float)fps);
        float angular=sine(yaw-lastYaw)*fps;
        last=origin;lastYaw=yaw;
        if(f==start)continue;
        Vec force=mul(sub(prior,speed),(float)fps);
        float torque=(priorSpin-angular)*fps;
        prior=speed;priorSpin=angular;
        if(f==start+1&&start>0)continue;
        // Limit the impulse from a discontinuous blocking key, not the
        // preceding trajectory. A cut cannot fling hair across the face.
        force=vec(clamp(force.x,-9,9),clamp(force.y,-9,9),clamp(force.z,-12,12));
        torque=clamp(torque,-30,30);
        for(int k=0;k<3;k++){
            float length=.15f+.037f*k;
            float stiffness=9.81f/length+82-29*k;
            float damping=(1.12f-.12f*k)*root(stiffness);
            float upper=395-46.f*k;
            for(int j=0;j<substeps;j++){
                Vec m=r->lockMid[k];
                Vec accel=sub(mul(force,.34f),add(mul(m,upper),mul(midSpeed[k],26)));
                accel.z-=m.z*250+midSpeed[k].z*7;
                midSpeed[k]=add(midSpeed[k],mul(accel,dt));
                r->lockMid[k]=add(m,mul(midSpeed[k],dt));
                midSpin[k]+=dt*(.46f*torque-upper*r->lockMidTurn[k]-24*midSpin[k]);
                r->lockMidTurn[k]+=dt*midSpin[k];
                Vec q=r->lockOffset[k],v=velocity[k];
                Vec a=sub(mul(force,.18f),add(mul(sub(q,m),stiffness),mul(v,damping)));
                a.z-=q.z*250+v.z*12;
                velocity[k]=add(v,mul(a,dt));
                r->lockOffset[k]=add(q,mul(velocity[k],dt));
                spin[k]+=dt*(.27f*torque-stiffness*(r->lockTurn[k]-r->lockMidTurn[k])-damping*spin[k]);
                r->lockTurn[k]+=dt*spin[k];
            }
        }
    }
}
BOOL lockResponseTest(const Project *p,int i){
    // The audition turns in place until frame 12, then holds still.
    // Three modes should respond differently and converge after release.
    float peak[3]={0},end[3]={0};
    for(int f=12;f<=60;f+=4){
        Rig r={0};
        lockMotion(&r,p,i,p->obj[i].base,f);
        for(int j=0;j<3;j++){
            float value=r.lockTurn[j]*r.lockTurn[j];
            if(value>peak[j])peak[j]=value;
            end[j]=value;
        }
    }
    for(int j=0;j<3;j++)if(!(peak[j]>1e-6f&&end[j]<peak[j]*.05f))return FALSE;
    return peak[0]!=peak[1]&&peak[1]!=peak[2];
}
// The inspector and the movie renderer run synchronously on the same
// thread. Reuse one mesh arena and reset the street shadow cache on exit.
static Mesh moving;
static BOOL studyDirty;
static Vec reverseFacing(Vec v){return vec(-v.x,-v.y,v.z);}
void actorCues(Rig *r,const Project *p,int i,const Object *o,Pose a,int frame){
    authoredCues(r,p,i,o,a,frame);
    ContactFrame *result=solveContacts(p,frame);
    r->correction=result->actor[i];
    release(result);
}
// A standing hold keeps the solved feet and redirects a small fraction
// of sway up the legs. Only the rendering snapshot is adjusted. Rotate
// the head around the neck used for the hair, not around the floor mark.
static void easeAfterRise(DropMap *map,const LifeSample *life){
    DropSample *f=&map->snapshot;
    Vec shift=life->neckShift;
    for(int k=0;k<2;k++){
        f->pos[D_KNEE+k].x+=.5f*life->shift;
        f->pos[D_HIP+k].x+=life->shift;
        f->pos[D_SHOULDER+k]=add(f->pos[D_SHOULDER+k],shift);
        f->pos[D_ELBOW+k]=add(f->pos[D_ELBOW+k],shift);
        Vec hand=add(shift,vec(-.10f*life->rate,.018f*life->finger[k],0));
        f->pos[D_WRIST+k]=add(f->pos[D_WRIST+k],hand);
        f->pos[D_HAND+k]=add(f->pos[D_HAND+k],hand);
    }
    f->pos[D_CHEST]=add(f->pos[D_CHEST],shift);
    f->pos[D_BACK]=add(f->pos[D_BACK],shift);
    Vec old=f->head.up;
    float yaw=life->restTurn/DEG;
    Vec up=turn(add(mul(old,cosine(life->nod)),mul(f->head.front,-sine(life->nod))),yaw);
    f->head.right=turn(f->head.right,yaw);
    f->head.up=up;f->head.front=cross(up,f->head.right);
    Vec pivot=mul(sub(up,old),.113f*map->scene.height);
    f->pos[D_HEAD]=add(f->pos[D_HEAD],add(shift,pivot));
}
static void bodyCues(Rig *r,const Project *p,int i,const Object *o,Pose a,int frame,const LifeSample *life);
void authoredCues(Rig *r,const Project *p,int i,const Object *o,Pose a,int frame){
    const LifeSample *life=lifeTrack(p,i)+limit(frame,0,p->frames-1);
    bodyCues(r,p,i,o,a,frame,life);
    Expression *e=&r->expression;
    if(life->pant>.0001f){
        // Gasp during inhalation, release the jaw on exhalation. Speech
        // retains priority over this involuntary mouth movement.
        float chest=anatomyAt(e,frame,p->fps,o->appearance).breath;
        float pant=life->pant*(1-.72f*life->flinch);
        e->jaw+=(1-e->jaw)*pant*(.18f+.64f*chest)*(1-e->press);
        e->flare+=pant*.45f*chest*(1-e->flare);
        e->round+=.18f*pant*(1-e->round);
        e->inner-=.18f*life->flinch;
        e->brow+=.19f*pant-.28f*life->flinch;
        e->lidDrop+=life->flinch*(1-e->lidDrop);
    }
    // Every late body cue must reach the facial muscles and jaw hinge.
    resolveExpression(e);
    if(r->features&&p->profiles[i].photo&&p->faces[i].guides[FRONT_REF].enabled)
        facialDynamics(r,p,i,frame);
    r->speech=e->jaw;
}
static void bodyCues(Rig *r,const Project *p,int i,const Object *o,Pose a,int frame,const LifeSample *life){
    r->timeline=p;
    r->eyeFrame=frame;r->eyeActor=i;
    r->seated=sittingAt(p,o->id,frame,&r->cushion);
    const Beat *beat=speakingAt(p,frame);
    r->expression=expressionAt(p,i,frame,a,beat);
    lifeFace(&r->expression,life);
    r->speech=r->expression.jaw;
    const Beat *drop=lastDrop(p,o->id,frame);
    if(drop){
        // The inspector may solve another actor before consuming this pose.
        static DropMap maps[OBJECTS];
        const DropSample *f=dropPose(p,i,drop,frame,maps+i);
        if(f&&frame>=drop->last&&maps[i].scene.cue.rise){
            rebaseRise(maps+i,drop->to);
            if(life->held&&maps[i].scene.entry.mass)easeAfterRise(maps+i,life);
        }
        if(f){
            r->drop=maps+i;r->action=drop;r->route=p->routes+(drop-p->drama.beats);
            Expression *e=&r->expression;
            float blink=clamp((f->normal-950)/1400,0,1);
            e->cheekLag=f->cheekLag;
            float side=f->reach[1]-f->reach[0];
            e->gazeX=clamp(e->gazeX+side*(1.6f+.84f*life->bracing),-3.8f,3.8f);
            e->gazeZ+=(-1.3f-e->gazeZ)*f->guard;
            e->startle=f->guard;
            e->lidDrop+=blink*(1-e->lidDrop);
            e->squint+=.53f*f->guard*(1-e->squint);
            e->press+=.58f*f->guard*(1-e->press);
            e->inhalation+=.33f*f->guard;
            return;
        }
    }
    const Route *route=beat?p->routes+(beat-p->drama.beats):NULL;
    BOOL rear=skidPeer(beat,route,o->id);
    if(braceMember(beat,o->id)||rear){
        r->action=beat;r->route=route;
        r->brace=rear?skidAt(route,skidTime(route,beatPhase(beat,frame))).arm:
            braceAt(&route->brace,(float)(frame-beat->first)/p->fps);
        r->helping=rear||o->id==beat->target;
        const BraceState *q=&r->brace;
        Expression *e=&r->expression;
        float alert=r->helping?clamp((q->time-.112f)*8,0,1)*clamp((2.16f-q->time)*1.5f,0,1):
            clamp(3.9f*q->travel,0,1);
        float effort=clamp(q->normal/145,0,1);
        if(!rear&&directed(&route->brace)&&!r->helping){
            alert=clamp(1.3f*effort+6*q->drop,0,1);
            float turn=exchangeAt(&route->brace,q->time)->body[0].angle[THORAX].z;
            e->roll-=.25f*turn;
            e->yaw-=.38f*turn;
        }
        e->pitch-=(r->helping?.14f:.26f)*alert;
        e->gazeZ+=(-1.28f-e->gazeZ)*alert;
        e->gazeX*=1-alert;e->yaw*=1-alert;
        e->inhalation+=.25f*alert;e->brow+=.22f*alert;
        e->press=clamp(e->press+.32f*effort,0,1);
        e->squint=clamp(e->squint+.35f*effort,0,1);
        if(!rear&&!r->helping&&route->brace.soleGrip){
            const Fall *f=&exchangeAt(&route->brace,q->time)->balance.fall;
            float close=clamp((f->palm[0]+f->palm[1])/510,0,1);
            e->lidDrop+=close*(1-e->lidDrop);
            e->press+=f->guard*(1-e->press)*.67f;
            e->inhalation+=.28f*f->guard;
        }
        if(r->helping&&q->reach>0){
            // Resolve the other actor in their own unscaled floor frame.
            // Only the helper reads the subject, never the converse.
            int n=findObject(p,beat->actor);
            Rig source={.cs=1,.shape=&p->profiles[n].shape};
            Object body;
            Pose mark=stagePose(p,p->obj+n,frame,&body);
            authoredCues(&source,p,n,&body,mark,frame);
            StudyPose *pose=allocate(sizeof *pose);
            capturePose(&source,&body,mark,frame,p->fps,pose);
            for(int k=0;k<2;k++){
                if(rear){
                    Vec origin=turn(sub(mark.position,a.position),-a.angle);
                    ContactPatch *c=&r->sleeves[k];*c=pose->patch[k];
                    c->point=add(origin,c->point);
                    for(int digit=0;digit<4;digit++)for(int j=0;j<3;j++)
                        c->pads[digit][j]=add(origin,c->pads[digit][j]);
                    continue;
                }
                ContactPatch patch=pose->patch[1-k];
                Vec between=vec(0,handGap(&route->brace),0);
                r->sleeves[k]=(ContactPatch){add(between,reverseFacing(patch.point)),
                    reverseFacing(patch.out),reverseFacing(patch.up)};
                for(int iPad=0;iPad<5;iPad++)for(int j=0;j<3;j++)
                    r->sleeves[k].pads[iPad][j]=add(between,reverseFacing(patch.pads[iPad][j]));
            }
            release(pose);
        }
        return;
    }
    BOOL team=teamMember(beat,route,o->id);
    if(beat&&(beat->actor==o->id||team)){
        r->action=beat;r->route=p->routes+(beat-p->drama.beats);
        r->greeting=reachAt(beat,(float)frame);
        if(beat->action==WALK_TO){
            const WalkFrame *f=walkAt(&route->walk,frame-beat->first);
            Expression *e=&r->expression;
            float watch=f->watchGround,lead=f->lookTurn;
            e->yaw+=.43f*lead;
            e->gazeX=clamp(e->gazeX-3.45f*lead,-3.8f,3.8f);
            e->pitch-=.18f*watch;
            e->gazeZ+=watch*(-1.78f-e->gazeZ);
            e->focusMeters+=watch*(1.65f-e->focusMeters);
            e->inhalation+=.14f*f->travel+.15f*f->body.response;
            e->startle=f->startle;
            e->squint+=.46f*f->startle*(1-e->squint);
            e->press+=.32f*f->startle*(1-e->press);
            e->pitch-=.105f*f->startle;
            e->yaw-=.38f*f->startle*f->body.head.z;
        }
        if(beat->action==STEADY_SELF){
            const Shape *shape=&p->profiles[i].shape;
            float w=shape->build?.96f*(shape->build*.01f):(o->appearance?.91f:1);
            float h=shape->height?shape->height/180.f:(o->appearance?.949f:1);
            const BalanceFrame *f=balanceAt(beat,route,frame,p->fps,w,h);
            Expression *e=&r->expression;
            float alert=f->response;
            e->squint+=.46f*alert*(1-e->squint);
            e->press+=.33f*alert*(1-e->press);
            e->inhalation+=.43f*alert;
            e->gazeZ+=(-.82f-e->gazeZ)*alert;
            e->yaw-=.46f*f->head.z;
        }
        r->load=team?teamLoad(beat,route,beat->actor!=o->id,beatPhase(beat,frame)):
            actionLoad(beat,r->route,frame,p->fps);
        if(beat->action==HAUL&&skidding(route)){
            Skid s=skidAt(route,skidTime(route,beatPhase(beat,frame)));
            r->brace=s.arm;
            // The freed left hand presses the inside edge of the source bench.
            r->brace.reach=s.plant;
            if(s.plant){
                r->brace.normal=s.benchForce;
                ContactPatch *top=r->sleeves;
                *top=(ContactPatch){{-.608f,.390f,.80f},{0,0,1},{0,1,0}};
                static const float finger[]={.071f,.078f,.073f,.061f};
                for(int d=0;d<4;d++)for(int j=0;j<3;j++){
                    float u=j==2?1:j==1?.54f:0;
                    top->pads[d][j]=add(top->point,vec((.027f-.018f*d)*(1+.23f*u),
                        .017f+finger[d]*u,j==2?.0076f:.0089f));
                }
            }
        }
        if(r->load.kind){
            const LoadPose *load=&r->load;
            Expression *e=&r->expression;
            float watch=load->focus;
            if(team){
                // The head has its own upright frame. Track the rail on
                // pickup, glance at the partner and check the landing.
                e->yaw*=1-load->reach;e->gazeX*=1-load->reach;
                float left=(1-load->phase)*load->seconds;
                float lower=clamp((2.83f-left)*1.7f,0,1)*load->reach;
                float tip=clamp(3*root(load->pitch*load->pitch),0,.46f);
                watch=clamp(watch+tip+.45f*lower,0,1);
                e->pitch=-.19f*watch+.096f*load->lift;
                e->gazeZ=-2.9f*watch;
                e->brow+=clamp(2*load->pitch,-.13f,.19f);
                e->brow+=.32f*load->alarm;
                e->inhalation+=.34f*load->alarm;
                e->roll-=.55f*load->brace;
                e->yaw-=.54f*load->brace;
                if(load->protect.side){
                    const Protection *g=&load->protect;
                    watch=clamp(watch+.18f*g->plant-.52f*g->join,0,1);
                    e->inhalation+=.34f*g->kneel;
                    e->gazeX+=g->side*(1.42f*g->plant-1.68f*g->join);
                    e->press=clamp(e->press+.24f*g->plant,0,1);
                }
            }
            e->pitch-=watch*(.50f-.115f*load->lift);
            e->brow+=.28f*load->recoil;
            e->pitch-=.17f*load->recoil;
            e->gazeZ+=watch*(-1.75f-e->gazeZ);
            e->gazeX+=watch*((load->kind==LIFT_CRATE?0:1.4f)-e->gazeX);
            e->gazeX+=1.48f*load->slip*load->reach;
            e->focusMeters+=watch*(.65f-e->focusMeters);
            e->inhalation+=.25f*load->effort;
            e->squint=clamp(e->squint+.24f*load->effort,0,1);
            e->press=clamp(e->press+.26f*load->effort,0,1);
        }
    }
}
static void updateBounds(Mesh *mesh){
    for(int i=0;i<mesh->count;i++){
        Bounds *b=mesh->bounds+i/BATCH;
        Facet *f=mesh->faces+i;
        if(i%BATCH==0)b->lo=b->hi=f->a.p;
        else extend(b,f->a.p);
        extend(b,f->b.p);extend(b,f->c.p);
    }
}
void inspectBody(Surface *s,const Project *p,int actor,int frame,Inspection view,int w,int h){
    const Object *obj=p->obj+actor;
    const Shape *shape=&p->profiles[actor].shape;
    float height=shape->height?shape->height/180.f:(obj->appearance?.949f:1);
    float width=shape->build?.0096f*shape->build:(obj->appearance?.91f:1);
    static StudyPose study;
    static Object current;
    StudyPose *follow=view.follow&&(view.visible&~FACE_MASK)?&study:NULL;
    Pose pose=stagePose(p,obj,frame,follow?&current:NULL);
    Vec light=unit(vec(.52f,.85f,.69f));
    Rig r={&moving,{0},{width,width,height},light,1,0,2,{0},TRUE,FALSE};
    r.features=&p->faces[actor].features;r.shape=shape;
    actorCues(&r,p,actor,obj,pose,frame);
    Expression e=r.expression;
    Anatomy body=anatomyAt(&e,frame,p->fps,obj->appearance);
    body.follow=follow;
    if(!follow)r.load=(LoadPose){0};
    body.explode=follow?0:view.explode;body.selected=view.selected;
    FacialFrame face;
    Features features;
    static Makeup makeup;
    body.faceOnly=(view.visible&~FACE_MASK)==0;
    body.hair=obj->appearance;
    if(follow||(view.visible&FACE_MASK)){
        if(bindMakeup(&makeup,p,actor,360))r.makeup=&makeup;
        features=headFeatures(&r);r.features=&features;
        prepareHead(&r,body.hair,&face);
        U32 seed=r.makeup?(U32)r.makeup->frontId:(U32)obj->id;
        body.opening=blinkAperture((float)frame/p->fps,seed,body.hair)*(1-e.lidDrop);
    }
    if(follow){
        capturePose(&r,&current,pose,frame,p->fps,follow);
        memcpy(body.shoulder,follow->shoulder,sizeof body.shoulder);
        view.yaw-=pose.angle-stagePose(p,obj,0,NULL).angle;
    }
    startFrame(s,w,h,studyCamera(&view,height,width,w,h,follow),0,0);
    s->skullId=r.makeup?r.makeup->skullId:0;
    s->street=FALSE;s->clay=FALSE;s->study=TRUE;s->makeup=NULL;
    s->light=light;r.eye=s->eye;
    shadowBegin(s,vec(0,0,.96f),TRUE);studyDirty=TRUE;
    reserveMesh(&moving,MOVING_FACETS);
    if(follow)follow->trunk.eye=follow->head.eye=s->eye;
    for(int id=0;id<PART_COUNT;id++)if(view.visible&PART_BIT(id)){
        body.visible=PART_BIT(id);
        s->current=id+1;moving.count=0;
        static Rig layer;
        layer=r;
        Vec offset=follow?posedLayer(&layer,follow,id,view.explode):vec(0,0,0);
        if(PART_BIT(id)&FACE_MASK){
            layer.scale.x=shape->face?shape->face*.01f:(body.hair?.97f:1.012f);
            layer.scale.y=shape->face?1:(body.hair?.96f:1);
            if(layer.makeup&&id==GLOBES){
                static Rig head;
                head=layer;
                studyHead(&head);
                placeGlobes(&head,body.hair,body.opening,160);
            }
        }
        assemble(&layer,&body);
        if(follow&&(id==ARM_BONES||id==LEG_BONES||id==ARM_MUSCLE||id==LEG_MUSCLE)){
            poseLimbs(&moving,id,follow,offset);
            if(id==ARM_BONES){
                static Rig hands;
                hands=r;
                float scale=r.load.haul?1:height;
                hands.origin=offset;
                for(int i=0;i<2;i++){
                    if(!liftingHand(&r.load,i?1:-1)){
                        hands.scale=vec(1,1,1);
                        posedDigits(&hands,follow->arm+i);
                        continue;
                    }
                    hands.scale=vec(1,1,scale);
                    Vec wrist=follow->arm[i].wrist,elbow=follow->arm[i].elbow;
                    wrist.z/=scale;elbow.z/=scale;
                    loadHand(&hands,i?1:-1,wrist,elbow,1,0);
                }
            }
            updateBounds(&moving);
        }
        castShadow(s,&moving,0);
        submit(s,&moving);
    }
    develop(s);
}
static void drawScene(Surface *s,const Project *p,int frame,int which,int w,int h,const EyePreview *eyes,BOOL solve){
    static Mesh harbor;
    static Vec lastOrigin,lastScale,lastLight;
    static float lastAngle;
    static int lastSeason;
    static U32 lastColor;
    static BOOL hasHarbor;
    startFrame(s,w,h,cameraAt(p,frame,which),frame>=p->night,frame>=p->fog);
    s->light=turn(s->light,p->lightAngle);
    reserveMesh(&moving,MOVING_FACETS);
    s->clay=eyes&&eyes->clay;
    s->matched[0]=s->matched[1]=0;
    memset(s->fitRows,0,sizeof s->fitRows);s->fitYaw=0;
    const Object *street=NULL;
    for(int i=0;i<p->count;i++)if(p->obj[i].type==STREET)street=&p->obj[i];
    s->street=street!=NULL;
    Vec center=vec(0,4,0);
    BOOL changed=studyDirty||hasHarbor!=s->street||!same(lastLight,s->light);
    studyDirty=FALSE;
    if(street){
        Pose a=atFrame(street,frame);
        Rig r=rigFor(s,&harbor,street,a);
        center=world(&r,vec(0,4,0));
        s->quayOrigin=a.position;
        s->quayX=vec(r.cs,r.sn,0);s->quayY=vec(-r.sn,r.cs,0);s->quayScale=r.scale;
        s->time=(float)frame/p->fps;
        changed=changed||!same(a.position,lastOrigin)||!same(street->size,lastScale)||
            lastAngle!=a.angle||lastColor!=street->color||lastSeason!=p->season;
        if(changed){
            reserveMesh(&harbor,262144);
            harbor.count=0;
            buildHarbor(&r,street->color,p->season);
            lastOrigin=a.position;lastAngle=a.angle;lastScale=street->size;
            lastColor=street->color;lastSeason=p->season;
        }
    }
    hasHarbor=s->street;lastLight=s->light;
    shadowBegin(s,center,changed);
    drawSky(s);
    if(street){
        if(changed)castShadow(s,&harbor,1);
        s->current=street->id;submit(s,&harbor);
    }
    ContactFrame *contacts=solve?solveContacts(p,frame):NULL;
    for(int i=0;i<p->count;i++){
        const Object *o=&p->obj[i];
        if(o->type==STREET)continue;
        // Like moving, these buffers belong to the sequential actor pass.
        static Object body;
        static Makeup makeup;
        Pose a=stagePose(p,o,frame,&body);
        if(o->type==ACTOR)o=&body;
        Rig r=rigFor(s,&moving,o,a);
        s->current=o->id;moving.count=0;
        switch(o->type){
            case ACTOR:{
                Vec d=sub(s->eye,a.position);
                float height=1.8f*o->size.z*s->focal/clamp(root(dot(d,d)),.1f,10000);
                r.detail=height>240?2:height>64?1:0;
                r.shape=&p->profiles[i].shape;
                r.features=&p->faces[i].features;
                authoredCues(&r,p,i,o,a,frame);
                if(contacts){
                    r.correction=contacts->actor[i];
                    if(contacts->pressure[i].count)r.pressure=contacts->pressure+i;
                }
                // The head and the body need different subdivisions. A close
                // camera may be much nearer the eyes than the actor's feet.
                float stature=o->size.z*(r.shape->height?.01f*r.shape->height:(o->appearance?1.71f:1.8f));
                if(r.drop)d=sub(s->eye,add(a.position,turn(r.drop->sample->pos[D_HEAD],a.angle)));
                else d.z-=stature*.92f+r.seated*(r.cushion-.48f*stature);
                float headPixels=stature*.138f*s->focal/clamp(root(dot(d,d)),.075f,10000);
                r.headDetail=headPixels>=92?2:headPixels>=12?1:0;
                r.projectedHead=headPixels;
                if(bindMakeup(&makeup,p,i,headPixels))r.makeup=&makeup;
                if(r.makeup&&headPixels>=38)s->skinDetail=TRUE;
                if(frame>0&&r.makeup&&(r.headDetail==2||(!r.makeup->cropped&&r.headDetail)))
                    lockMotion(&r,p,i,a,frame);

                r.preview=eyes;
                buildActor(&r,o,a,frame,p->fps);
                if(p->count==1&&r.makeup){
                    memcpy(s->fitRows,r.makeup->surface->rows,sizeof s->fitRows);
                    s->fitYaw=r.makeup->surface->yaw;
                    s->skullId=r.makeup->skullId;
                    memcpy(s->matched,r.makeup->surface->matched,sizeof s->matched);
                    s->profileRoot=world(&r,vec(0,.080f,r.makeup->eye*.001f));
                    s->profileBase=world(&r,vec(0,.080f,-.003f));
                }
                break;
            }
            case CHAIR:buildChair(&r,o->color);break;
            case CARGO:{
                float tilt=crateTilt(p,o->id,frame);
                const Beat *b=speakingAt(p,frame);
                if(b&&b->action==HAUL&&b->target==o->id){
                    const Route *path=p->routes+(b-p->drama.beats);
                    if(skidding(path)&&looseAge(path,beatPhase(b,frame))>=0){
                        Flight q=skidAt(path,skidTime(path,beatPhase(b,frame))).box;
                        // Yaw already belongs to the persistent world pose.
                        float c=clamp(root(q.x.x*q.x.x+q.x.y*q.x.y),.00001f,1);
                        r.tiltSin=-q.x.z;r.tiltCos=c;
                        r.nodSin=q.y.z/c;r.nodCos=q.z.z/c;
                    }
                }
                if(b&&b->action==TEAM_LIFT&&b->target==o->id){
                    const TeamLift *t=&p->routes[b-p->drama.beats].team;
                    float pitch=teamSample(t,beatPhase(b,frame)).angle;
                    if(cosine((b->from.angle-a.angle)*DEG)<0)pitch=-pitch;
                    r.nodCos=cosine(pitch);r.nodSin=sine(pitch);r.tiltCos=1;
                }
                if(tilt){
                    r.nodCos=1;r.tiltCos=cosine(tilt);r.tiltSin=sine(tilt);
                }
                sceneProp(&r,CARGO);break;
            }
            case WORKBENCH:sceneProp(&r,WORKBENCH);break;
            case BOX:
                if(o->appearance&&o->size.z>.4f&&o->size.y>.5f)parapet(&r,o);
                else box(&r,vec(0,0,.5f),vec(1,1,1),o->color,PLASTER);
                break;
            case GROUND:
                box(&r,vec(0,0,-.025f),vec(1,1,.05f),o->color,STONE);
                if(o->appearance)wetFilm(&r,o);
                break;
            case COLUMN:rod(&r,vec(0,0,0),vec(0,0,1),.5f,.5f,o->color,PLASTER,32);break;
        }
        s->makeup=r.makeup;
        castShadow(s,&moving,0);submit(s,&moving);
        s->makeup=NULL;
    }
    release(contacts);
    develop(s);
    groundContact(s,p,frame);
    if(!eyes||!eyes->clean)drawDialogue(s,p,frame);
}
void render(Surface *s,const Project *p,int frame,int which,int w,int h){
    drawScene(s,p,frame,which,w,h,NULL,TRUE);
}
// Only the comparison export uses this reference view. The same camera,
// actor keys, costume, lighting and sampling are used in both passes.
void renderUncorrected(Surface *s,const Project *p,int frame,int w,int h){
    drawScene(s,p,frame,0,w,h,NULL,FALSE);
}
void renderPortrait(Surface *s,const Project *p,int frame,int side,const EyePreview *eyes){
    drawScene(s,p,frame,0,side,side,eyes,TRUE);
}
