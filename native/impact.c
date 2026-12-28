#include "tumble.h"
#include "forward.h"
#include "team.h"
#include "skid.h"
#include "anatomy.h"
#include "walk.h"

static Vec local(const DropMap *m,Vec v){
    return vec(m->c*v.x+m->s*v.y,m->c*v.y-m->s*v.x,v.z);
}
static Vec global(const DropMap *m,Vec v){
    return vec(m->c*v.x-m->s*v.y,m->s*v.x+m->c*v.y,v.z);
}
Vec clipDrop(const DropMap *m,Vec out){
    // Collision cores are smaller than local clothing, hair and digits.
    // Project the remaining envelope against the actual stage surfaces.
    for(int i=0;i<m->scene.count;i++){
        const SolidBox *b=m->scene.box+i;
        Vec d=sub(out,b->centre);
        Vec p=vec(d.x*b->c+d.y*b->s,d.y*b->c-d.x*b->s,d.z);
        float x=b->half.x-(p.x<0?-p.x:p.x);
        float y=b->half.y-(p.y<0?-p.y:p.y);
        float z=b->half.z-(p.z<0?-p.z:p.z);
        if(x<=0||y<=0||z<=0)continue;
        Vec axis=x<y&&x<z?mul(vec(b->c,b->s,0),p.x<0?-1.f:1.f):
            y<z?mul(vec(-b->s,b->c,0),p.y<0?-1.f:1.f):vec(0,0,p.z<0?-1.f:1.f);
        out=add(out,mul(axis,clamp(x,0,y<z?y:z)));
    }
    if(out.z<0)out.z=0;
    return out;
}
void deformDrop(const DropMap *m,Vec *point,Vec *normal){
    Vec base=local(m,sub(*point,m->origin)),out=base,dir=local(m,*normal);
    warpGel(m,base,&out,&dir);
    out=clipDrop(m,out);
    *point=add(m->origin,global(m,out));
    *normal=unit(global(m,dir));
}
// Rebuild the two last locomotion poses in one fixed frame. Do not ask
// the scene for authored cues here: that would re-enter the fall solver
// via the breath track. The physical skeleton only needs the walk rig.
static void sampleEntry(Vec *v,const Project *p,int index,int j,int frame,DropEntry *entry){
    static StudyPose pose;
    const Beat *drop=p->drama.beats+j,*walk=drop-1;
    const Route *r=p->routes+j-1;
    const WalkFrame *f=walkAt(&r->walk,frame-walk->first);
    Pose mark=walk->from;
    mark.position=add(mark.position,turn(f->root.position,mark.angle));
    mark.angle=walkAngle(mark.angle+f->root.angle);
    Rig rig={.cs=1,.shape=&p->profiles[index].shape,.action=walk,.route=r};
    rig.expression.startle=f->startle;
    capturePose(&rig,p->obj+index,mark,frame,p->fps,&pose);
    for(int k=0;k<2;k++){
        const LegPose *leg=pose.motion.leg+k;
        const ArmJoints *arm=pose.arm+k;
        v[D_HIP+k]=leg->hip;v[D_KNEE+k]=leg->knee;v[D_ANKLE+k]=leg->ankle;
        float length=.163f*pose.width,h=.055f*pose.height;
        float c=cosine(leg->pitch),s=sine(leg->pitch);
        v[D_TOE+k]=add(leg->ankle,turn(vec(0,c*length+s*h,s*length-c*h),leg->yaw));
        v[D_SHOULDER+k]=arm->shoulder;v[D_ELBOW+k]=arm->elbow;v[D_WRIST+k]=arm->wrist;
        v[D_HAND+k]=add(arm->wrist,mul(unit(sub(arm->palm,arm->wrist)),.105f*pose.height));
    }
    Vec hip=mixV(v[0],v[1],.5f),shoulder=mixV(v[2],v[3],.5f);
    Vec up=unit(sub(shoulder,hip)),front=unit(cross(up,sub(v[3],v[2])));
    Vec chest=add(hip,mul(up,.317f*pose.height));
    v[D_CHEST]=add(chest,mul(front,.064f*pose.width));
    v[D_BACK]=sub(chest,mul(front,.066f*pose.width));
    v[D_HEAD]=world(&pose.head,vec(0,-.016f,1.666f));
    if(entry){
        // Carry the walking head frame independently of shoulder roll.
        // Use differences so that the pivot and the actor's translation cancel.
        Vec right=sub(world(&pose.head,vec(.1f,-.016f,1.666f)),v[D_HEAD]);
        Vec headUp=sub(world(&pose.head,vec(0,-.016f,1.766f)),v[D_HEAD]);
        float yaw=mark.angle-drop->from.angle;
        entry->headRight=turn(unit(right),yaw);
        entry->headUp=turn(unit(headUp),yaw);
    }
    Vec origin=turn(sub(mark.position,drop->from.position),-drop->from.angle);
    for(int i=0;i<D_COUNT;i++)v[i]=add(origin,turn(v[i],mark.angle-drop->from.angle));
}
void seedFromWalk(DropEntry *e,const Project *p,int index,int j){
    *e=(DropEntry){0};
    if(j<=0||p->drama.beats[j-1].action!=WALK_TO||!p->routes[j-1].walk.interrupted)return;
    const Beat *b=p->drama.beats+j;
    const WalkPlan *plan=&p->routes[j-1].walk;
    Vec prev[D_COUNT];
    sampleEntry(prev,p,index,j,b->first-1,NULL);
    sampleEntry(e->point,p,index,j,b->first,e);
    const WalkFrame *f=walkAt(plan,b->first-b[-1].first);
    float turnTo=b[-1].from.angle-b->from.angle;
    e->mass=f->body.mass;e->alert=f->startle;
    e->linear=turn(f->body.velocity,turnTo);e->spin=turn(f->body.spin,turnTo);
    e->field=f->body.field;e->lag=f->lag;
    e->garment=f->garment;
    for(int k=0;k<2;k++){e->load[k]=f->body.load[k];e->fatigue[k]=f->fatigue[k];}
    for(int i=0;i<D_COUNT;i++)e->velocity[i]=mul(sub(e->point[i],prev[i]),(float)p->fps);
    int last=0;
    while(last+1<COUNT(plan->pushes)&&plan->pushes[last+1].level)last++;
    e->aim=turn(unit(walkSamples(plan)[plan->pushes[last].tick+1].body.push),turnTo);
}
void prepareDrop(DropScene *s,const Project *p,int index,const Beat *b){
    const Object *actor=p->obj+index;
    const Shape *shape=&p->profiles[index].shape;
    const Route *r=&p->routes[b-p->drama.beats];
    s->cue=r->drop;
    seedFromWalk(&s->entry,p,index,(int)(b-p->drama.beats));
    s->width=shape->build?.0096f*shape->build:(actor->appearance?.91f:1);
    s->height=shape->height?shape->height/180.f:(actor->appearance?.949f:1);
    s->friction=.5f*(soleTraction(p,b->from,-1,s->width)+soleTraction(p,b->from,1,s->width));
    s->count=0;
    for(int i=0;i<p->count;i++){
        const Object *o=p->obj+i;
        if(o->type!=BOX||o->count||o->walk)continue;
        Vec at=turn(sub(o->base.position,b->from.position),-b->from.angle);
        if(at.z+o->size.z<=.0001f||at.z>2.6f)continue;
        Vec h=mul(o->size,.5f);
        if(root(at.x*at.x+at.y*at.y)>root(h.x*h.x+h.y*h.y)+5)continue;
        at.z+=h.z;
        float yaw=(o->base.angle-b->from.angle)*DEG;
        s->box[s->count++]=(SolidBox){at,h,cosine(yaw),sine(yaw)};
    }
}
const Beat *lastDrop(const Project *p,int actor,int frame){
    for(int j=p->drama.count-1;j>=0;j--){
        const Beat *b=p->drama.beats+j;
        if(b->first>frame)continue;
        if(b->actor==actor){
            if(b->action!=TUMBLE)return NULL;
            return b;
        }
        const Route *route=p->routes+j;
        if((b->target==actor&&b->action==STUMBLE)||teamMember(b,route,actor)||skidPeer(b,route,actor))return NULL;
    }
    return NULL;
}
const DropSample *dropPose(const Project *p,int i,const Beat *b,int frame,DropMap *map){
    DropScene *s=&map->scene;
    prepareDrop(s,p,i,b);
    int tick=((frame-b->first)*DROP_HZ+p->fps/2)/p->fps;
    const DropSample *f=dropAt(s,tick);
    if(f)map->snapshot=*f;
    map->sample=f?&map->snapshot:NULL;
    map->count=0;
    map->c=cosine(b->from.angle*DEG);map->s=sine(b->from.angle*DEG);map->origin=b->from.position;
    if(f)for(int j=0;j<D_COUNT;j++)if(f->pad[j].skin>.00001f){
        map->active[map->count++]=j;
        solveGel(map->gel+j,f->pad+j);
    }
    return map->sample;
}
static void reorient(Axes *a,float yaw){
    a->right=turn(a->right,yaw);
    a->front=turn(a->front,yaw);
    a->up=turn(a->up,yaw);
}
// After the last tick the director and subsequent beats use the new
// stage mark. Express the held pose in that frame too, without moving
// the actor a second time or switching meshes on the last movie frame.
void rebaseRise(DropMap *m,Pose mark){
    DropSample *f=&m->snapshot;
    float yaw=-f->stand.angle;
    Vec translation=f->stand.position;
    for(int i=0;i<D_COUNT;i++){
        f->pos[i]=turn(sub(f->pos[i],translation),yaw);
        f->pad[i].normal=turn(f->pad[i].normal,yaw);
        f->pad[i].drag=turn(f->pad[i].drag,yaw);
        Drape *d=f->cloth+i;
        d->drift=turn(d->drift,yaw);d->rate=turn(d->rate,yaw);d->velocity=turn(d->velocity,yaw);
    }
    for(int i=0;i<m->count;i++){
        Gel *g=m->gel+m->active[i];
        reorient(&g->basis,yaw);
        for(int j=0;j<GEL_POINTS;j++)g->offset[j]=turn(g->offset[j],yaw);
    }
    reorient(&f->torso,yaw);reorient(&f->head,yaw);
    for(int k=0;k<2;k++)reorient(f->shoe+k,yaw);
    for(int i=0;i<m->scene.count;i++){
        SolidBox *b=m->scene.box+i;
        b->centre=turn(sub(b->centre,translation),yaw);
        Vec axis=turn(vec(b->c,b->s,0),yaw);
        b->c=axis.x;b->s=axis.y;
    }
    m->origin=mark.position;m->c=cosine(mark.angle*DEG);m->s=sine(mark.angle*DEG);
}
BOOL validDrop(const Project *p,int j,int index){
    const Beat *b=p->drama.beats+j;
    const Route *r=p->routes+j;
    const Object *o=p->obj+index;
    if((U32)r->drop.rise>1||(r->drop.rise&&b->last>=p->frames))return FALSE;
    Vec delta=sub(b->from.position,b->to.position);
    BOOL balance=b->action==STEADY_SELF;
    if((U32)r->drop.routed>1||(r->drop.routed&&(balance||!validPhysique(r->drop.physique))))return FALSE;
    if(balance&&(r->drop.rise||b->last>=p->frames||!validPhysique(r->drop.physique)))return FALSE;
    int seconds=balance?BALANCE_SECONDS:DROP_SECONDS+RISE_SECONDS*r->drop.rise;
    return !b->target&&!r->count&&!r->cushion&&b->last-b->first==seconds*p->fps&&
        (U32)r->drop.direction<DROP_DIRECTIONS&&r->drop.level>=1&&r->drop.level<=3&&
        (balance||r->drop.rise||(!dot(delta,delta)&&b->from.angle==b->to.angle))&&!b->from.pose&&!b->to.pose&&
        o->size.x==1&&o->size.y==1&&o->size.z==1;
}
static BOOL standingMark(const Project *p,int i,const Beat *b,Pose *end){
    static DropScene scene;
    prepareDrop(&scene,p,i,b);
    const DropSample *f=dropAt(&scene,DROP_HZ*(DROP_SECONDS+RISE_SECONDS));
    if(!f||f->phase!=RISE_BALANCE||f->torso.up.z<.985f||f->speed>.26f||
       f->pos[D_HEAD].z<1.58f*scene.height||f->blocks||
       !(f->pad[D_ANKLE].force+f->pad[D_TOE].force>0)||
       !(f->pad[D_ANKLE+1].force+f->pad[D_TOE+1].force>0))return FALSE;
    *end=b->from;
    end->position=add(end->position,turn(f->stand.position,b->from.angle));
    end->angle+=f->stand.angle;
    while(end->angle>180)end->angle-=360;
    while(end->angle< -180)end->angle+=360;
    return soleTraction(p,*end,-1,scene.width)>.13f&&soleTraction(p,*end,1,scene.width)>.13f;
}
// Test the recorded end only after object types, IDs and dimensions have
// been validated. Replacing the floor or putting a wall in the standing
// area cannot silently invalidate the mark of a subsequent action.
BOOL riseClear(const Project *p,int j){
    const Beat *b=p->drama.beats+j;
    int i=findObject(p,b->actor);
    if(j&&b[-1].action==WALK_TO&&p->routes[j-1].walk.interrupted){
        static DropScene scene;
        prepareDrop(&scene,p,i,b);
        if(!movingClear(&scene,p->fps))return FALSE;
    }
    if(!p->routes[j].drop.rise)return TRUE;
    Pose end;
    if(!standingMark(p,i,b,&end))return FALSE;
    Vec diff=sub(end.position,b->to.position);
    return dot(diff,diff)<.000001f&&end.angle==b->to.angle;
}
// Called only on an isolated edit. If there is not enough traction,
// time or clearance for a verified rise, retain the physical landing.
BOOL finishMovingDrop(Project *p,int index,int j,BOOL rise){
    Beat *b=p->drama.beats+j;
    DropCue *cue=&p->routes[j].drop;
    cue->rise=rise&&b->first+(DROP_SECONDS+RISE_SECONDS)*p->fps<60*p->fps;
    if(cue->rise&&!standingMark(p,index,b,&b->to)){
        cue->rise=0;b->to=b->from;
    }
    b->last=b->first+(DROP_SECONDS+cue->rise*RISE_SECONDS)*p->fps;
    if(b->last>=60*p->fps)return FALSE;
    if(p->frames<=b->last){
        if(p->cut==p->frames)p->cut=b->last+1;
        if(p->night==p->frames)p->night=b->last+1;
        if(p->fog==p->frames)p->fog=b->last+1;
        p->frames=b->last+1;
    }
    return TRUE;
}
// This support model assumes a dry, level floor. Check all landing
// positions and the swept body corridor before recording a new mark.
static BOOL balanceMark(const Project *p,int j,Pose *end){
    const Beat *b=p->drama.beats+j;
    int index=findObject(p,b->actor);
    const Object *o=p->obj+index;
    const Shape *shape=&p->profiles[index].shape;
    float w=shape->build?.96f*(shape->build*.01f):(o->appearance?.91f:1);
    float h=shape->height?shape->height/180.f:(o->appearance?.949f:1);
    const BalanceFrame *a=balanceAt(b,p->routes+j,b->first,p->fps,w,h);
    if(!a)return FALSE;
    const BalanceFrame *last=a+BALANCE_TICKS;
    Vec mid=mixV(last->foot[0],last->foot[1],.5f);
    if(!(dot(last->velocity,last->velocity)<.0004f&&mid.z==0&&dot(mid,mid)<.49f))return FALSE;
    *end=b->from;
    end->position=add(end->position,turn(mid,end->angle));
    for(int t=0;t<=BALANCE_TICKS;t++){
        const BalanceFrame *f=a+t;
        if(!t||f->steps!=f[-1].steps)for(int k=0;k<2;k++){
            Pose shoe=b->from;
            shoe.position=add(shoe.position,turn(f->foot[k],shoe.angle));
            if(soleTraction(p,shoe,0,w)<.71f)return FALSE;
        }
    }
    for(int i=0;i<p->count;i++){
        const Object *box=p->obj+i;
        if(box->type!=BOX||box->count||box->walk)continue;
        Vec center=sub(box->base.position,b->from.position);
        if(center.z+box->size.z<=.001f||center.z>2*h)continue;
        for(int t=0;t<=BALANCE_TICKS;t+=BALANCE_HZ/30){
            Vec pos=turn(sub(turn(a[t].com,b->from.angle),center),-box->base.angle);
            float x=.5f*box->size.x+.34f*w,y=.5f*box->size.y+.34f*w;
            if(pos.x>=-x&&pos.x<=x&&pos.y>=-y&&pos.y<=y)return FALSE;
        }
    }
    return TRUE;
}
BOOL balanceClear(const Project *p,int j){
    const Beat *b=p->drama.beats+j;
    Pose mark;
    if(!balanceMark(p,j,&mark))return FALSE;
    Vec diff=sub(mark.position,b->to.position);
    return dot(diff,diff)<.000001f&&mark.angle==b->to.angle;
}
static BOOL rehearse(Project *p,int i,int first,int direction,int level,int action,int rise){
    int seconds=action==STEADY_SELF?BALANCE_SECONDS:DROP_SECONDS+RISE_SECONDS*rise;
    int n=p->drama.count;
    if((U32)i>=(U32)p->count||p->obj[i].type!=ACTOR||n>=BEATS||
        first<0||first>=p->fps*60-seconds*p->fps||(n&&p->drama.beats[n-1].last>=first)||
        (U32)direction>=DROP_DIRECTIONS||level<1||level>3)return FALSE;
    int id=p->obj[i].id;
    const Beat *previous=lastDrop(p,id,first);
    if(seatAt(p,id,first)||(previous&&!p->routes[previous-p->drama.beats].drop.rise))return FALSE;
    Pose mark=stagePose(p,p->obj+i,first,NULL);
    mark.pose=0;
    int last=first+seconds*p->fps;
    Project *trial=allocate(sizeof *trial);*trial=*p;
    trial->drama.beats[n]=(Beat){id,0,action,first,last,mark,mark};
    trial->routes[n]=(Route){.drop={direction,level,rise,p->profiles[i].physique,action==TUMBLE}};
    trial->reactions[n]=(Reaction){0};
    trial->drama.count++;
    if(last>=p->frames){
        if(p->cut==p->frames)trial->cut=last+1;
        if(p->night==p->frames)trial->night=last+1;
        if(p->fog==p->frames)trial->fog=last+1;
        trial->frames=last+1;
    }
    Beat *b=trial->drama.beats+n;
    BOOL ok=action==STEADY_SELF?balanceMark(trial,n,&b->to):!rise||standingMark(trial,i,b,&b->to);
    ok=ok&&validProject(trial);
    if(ok)*p=*trial;
    release(trial);
    return ok;
}
BOOL planDrop(Project *p,int i,int first,int direction,int level){
    return rehearse(p,i,first,direction,level,TUMBLE,0);
}
BOOL planRise(Project *p,int i,int first,int direction,int level){
    return rehearse(p,i,first,direction,level,TUMBLE,1);
}
BOOL planBalance(Project *p,int i,int first,int direction,int level){
    return rehearse(p,i,first,direction,level,STEADY_SELF,0);
}
