#include "skid.h"
#include "cargo.h"
#include "haul.h"
#include "slip.h"
#include "team.h"
#include "brace.h"
#include "drama.h"

static float squared(Vec x,Vec y){Vec d=sub(x,y);return dot(d,d);}
static Vec station(Pose a,float z){return add(a.position,turn(vec(0,.55f,z),a.angle));}
static BOOL actorReady(const Project *p,int i){
    if(i<0||i>=p->count||p->obj[i].type!=ACTOR)return FALSE;
    Vec v=p->obj[i].size;
    return v.x==1&&v.y==1&&v.z==1;
}
static void parameters(const Project *p,int i,Route *r){
    const Shape *s=&p->profiles[i].shape;
    int slim=p->obj[i].appearance;
    float width=s->build?.0096f*s->build:(slim?.91f:1);
    r->carry.height=s->height?s->height/180.f:(slim?.949f:1);
    // An acting parameter, in equivalent kg of sustained hand force.
    r->carry.capacity=clamp(25*width*width*r->carry.height,17,30);
}
static int intervals(const Beat *b,const Route *r,int fps){
    float walk=haulSteps(b,r)*(.57f+.19f*r->carry.mass/r->carry.capacity);
    float seconds=r->carry.mass>r->carry.capacity?4.5f:
        dropped(r)&&!skidding(r)?2.5f+.5f*walk+3.6f:5.f+walk+pauseLength(r);
    // A lost load ends at the midpoint. Omit the final five seconds
    // of walking and setting down without moving the slip in time.
    if(r->cushion==SKID_LOST)seconds-=5;
    return (int)(seconds*fps+.9999f);
}
BOOL usesCargo(const Project *p,int id){
    for(int j=0;j<p->drama.count;j++){
        const Beat *b=p->drama.beats+j;
        const Route *r=p->routes+j;
        if(b->action==HAUL&&(b->target==id||r->carry.pickup==id||r->carry.drop==id))return TRUE;
        if(b->action==TEAM_LIFT&&(b->target==id||r->team.bench==id))return TRUE;
    }
    return FALSE;
}
BOOL addCarrySet(Project *p,int i,int frame){
    if(!actorReady(p,i)||p->count>OBJECTS-3||p->nextId>999997||seatAt(p,p->obj[i].id,frame))return FALSE;
    Pose a=stagePose(p,&p->obj[i],frame,NULL);
    Vec x=station(a,0),y=add(x,turn(vec(2,0,0),a.angle));
    if(x.x< -500||x.x>500||x.y< -500||x.y>500||x.z>499.2f||
       y.x< -500||y.x>500||y.y< -500||y.y>500)return FALSE;
    for(int k=0;k<p->count;k++){
        const Object *o=p->obj+k;
        if(o->type!=WORKBENCH&&o->type!=CARGO)continue;
        Vec v=stagePose(p,o,frame,NULL).position;
        if(squared(v,x)<.36f||squared(v,y)<.36f)return FALSE;
    }
    int n=p->count;
    insertObject(p,WORKBENCH,x);insertObject(p,WORKBENCH,y);
    insertObject(p,CARGO,station(a,.80f));
    for(int k=n;k<p->count;k++)p->obj[k].base.angle=a.angle;
    return TRUE;
}
// Objects belong to the scene. Seek directly to the last take that affects
// this ID, including after a second actor has moved it to another table.
Pose placedCargo(const Project *p,const Object *o,int frame){
    Pose a=o->base;
    for(int j=p->drama.count-1;j>=0;j--){
        const Beat *b=p->drama.beats+j;
        if(b->target!=o->id||frame<b->first)continue;
        const Route *r=p->routes+j;
        if(b->action==TEAM_LIFT){
            a.position=teamBase(&r->team,beatPhase(b,frame));
            float left=1-teamProgress(&r->team,beatPhase(b,frame));
            a.angle=p->obj[findObject(p,r->team.bench)].base.angle-r->team.alignment*left;
            break;
        }
        if(b->action!=HAUL)continue;
        float u=clamp((float)(frame-b->first)/(b->last-b->first),0,1);
        float freeTime=looseAge(r,u);
        if(skidding(r)&&freeTime>=0){
            Flight q=skidAt(r,skidTime(r,u)).box;
            Vec base=sub(q.center,mul(q.z,.1225f));
            a.position=add(haulPath(b,r,.5f).position,turn(base,b->from.angle));
            a.angle+=flightYaw(&q);
        }else if(freeTime>=0){
            BodyState box=tumble(r,freeTime);
            Vec mid=haulPath(b,r,.5f).position;
            a.position=add(mid,turn(crateBase(&box),b->from.angle));
        }else if(frame>=b->last)a.position=station(b->to,.80f);
        else{
            LoadPose load=haulLoad(b,r,u);
            a.position=add(carrierAt(b,r,u).position,turn(load.prop,b->from.angle));
        }
        break;
    }
    return a;
}
static BOOL matches(const Object *table,Pose a){
    return table->type==WORKBENCH&&table->base.angle==a.angle&&
        squared(table->base.position,station(a,0))<.000001f;
}
static BOOL validSkid(const Project *p,const Beat *b,const Route *r,int box);
BOOL validHaul(const Project *p,int j){
    const Beat *b=p->drama.beats+j;
    const Route *r=p->routes+j;
    int source=findObject(p,r->carry.pickup),dest=findObject(p,r->carry.drop),box=findObject(p,b->target);
    if(!actorReady(p,findObject(p,b->actor))||source<0||dest<0||source==dest||box<0||
       p->obj[box].type!=CARGO||p->obj[box].base.pose!=r->carry.mass||
       !(r->carry.capacity>=17&&r->carry.capacity<=30&&r->carry.height>=.83f&&r->carry.height<=1.14f&&
         r->carry.seconds>=4&&r->carry.seconds<=60)||(U32)r->count>COUNT(r->carry.path)||
       b->from.angle!=b->to.angle||b->from.position.z!=b->to.position.z||
       !matches(p->obj+source,b->from)||p->obj[dest].type!=WORKBENCH)return FALSE;
    Route expected={0};
    parameters(p,findObject(p,b->actor),&expected);
    if(r->carry.capacity!=expected.carry.capacity||r->carry.height!=expected.carry.height||
       (skidding(r)?!validSkid(p,b,r,box):r->cushion!=gripResult(r,p->obj[box].appearance))||
       r->carry.seconds!=(float)(b->last-b->first)/p->fps||intervals(b,r,p->fps)!=b->last-b->first)return FALSE;
    // Prior beats have been validated, later beats may still contain invalid data.
    Pose old=p->obj[box].base;
    for(int k=j-1;k>=0;k--){
        const Beat *prev=p->drama.beats+k;
        if(prev->action==TEAM_LIFT&&prev->target==b->target){
            if(p->routes[k].team.crossing.lower)return FALSE;
            old.position=add(p->routes[k].team.end,vec(0,0,.80f));
            old.angle=p->obj[findObject(p,p->routes[k].team.bench)].base.angle;
            break;
        }
        if(prev->action==HAUL&&prev->target==b->target){
            if(dropped(p->routes+k))return FALSE;
            old.position=station(prev->to,.80f);
            break;
        }
    }
    if(old.angle!=b->from.angle||squared(old.position,station(b->from,.80f))>.000001f)return FALSE;
    for(int k=0;k<r->count;k++)if(r->via[k].z!=b->from.position.z)return FALSE;
    if(r->carry.mass>r->carry.capacity)return !r->count&&squared(b->from.position,b->to.position)==0;
    return matches(p->obj+dest,b->to)&&haulLength(b,r)>.1f&&haulLength(b,r)<=5.001f&&
        squared(b->from.position,b->to.position)<=10.241f&&r->carry.seconds>5;
}
static BOOL fail(WCHAR *error,const WCHAR *msg){if(error)lstrcpyW(error,msg);return FALSE;}
BOOL benchOccupied(const Project *p,Vec bench,int frame){
    for(int k=0;k<p->count;k++)if(p->obj[k].type==CARGO){
        Vec d=sub(placedCargo(p,p->obj+k,frame).position,bench);
        if(d.z>.55f&&d.z<1.1f&&d.x*d.x+d.y*d.y<.27f)return TRUE;
    }
    return FALSE;
}
static BOOL prepare(const Project *p,int i,int frame,int cargoId,int benchId,BOOL skid,WCHAR *error,Beat *beat,Route *route){
    int j=p->drama.count;
    if(!actorReady(p,i)||seatAt(p,p->obj[i].id,frame))
        return fail(error,L"请使用原始缩放比例的站立演员。身高与体格可在角色设定中调整。");
    if(j>=BEATS||frame<0||frame>=60*p->fps||(j&&frame<=p->drama.beats[j-1].last))
        return fail(error,L"请移到已有排演之后，或先清空排演。");
    Beat b={0};Route r={0};
    b.actor=p->obj[i].id;b.action=HAUL;b.first=frame;
    b.from=b.to=stagePose(p,p->obj+i,frame,NULL);
    parameters(p,i,&r);
    float nearest=10.2401f;
    for(int k=0;k<p->count;k++){
        const Object *o=p->obj+k;
        if(o->base.angle!=b.from.angle)continue;
        if(o->type==CARGO&&(!cargoId||o->id==cargoId)&&
           squared(placedCargo(p,o,frame).position,station(b.from,.80f))<.000001f){
            b.target=o->id;r.carry.mass=o->base.pose;
            r.cushion=skid?SKID_HELD:gripResult(&r,o->appearance);
        }
        if(o->type!=WORKBENCH||o->base.position.z!=b.from.position.z)continue;
        if(matches(o,b.from)){r.carry.pickup=o->id;continue;}
        float d=squared(o->base.position,station(b.from,0));
        if((!benchId||o->id==benchId)&&d<nearest&&d>.25f&&!benchOccupied(p,o->base.position,frame)){
            nearest=d;r.carry.drop=o->id;
            b.to.position=sub(o->base.position,turn(vec(0,.55f,0),b.from.angle));
        }
    }
    if(!r.carry.pickup||!b.target)return fail(error,L"请让演员站在放有搬运箱的工作台前。Ctrl+4 可自动摆放。");
    if(!r.carry.drop)return fail(error,L"附近没有同向、同高的空工作台。");
    BOOL heavy=r.carry.mass>r.carry.capacity;
    if(heavy)b.to=b.from;
    // Start with the direct trip. If a detour adds steps, sweep scenery
    // over the longer time window before accepting the path.
    int end=frame+intervals(&b,&r,p->fps);
    do{
        b.last=end;
        if(end>=60*p->fps)return fail(error,L"本镜剩余时间不足。请缩短路线或新建镜头。");
        if(!haulRoute(p,i,b.target,frame,&b,&r)||haulLength(&b,&r)>5.001f)
            return fail(error,L"无法安全搬运。请检查工作台周围和沿途障碍，确保绕行全长不超过 5 米。");
        end=frame+intervals(&b,&r,p->fps);
    }while(end>b.last);
    b.last=end;
    r.carry.seconds=(float)(b.last-b.first)/p->fps;
    if(!skid&&dropped(&r)&&!haulClear(p,i,&b,&r))
        return fail(error,L"失手时没有足够的落箱或后退空间，请移开附近障碍。");
    *beat=b;*route=r;return TRUE;
}
BOOL canHaul(const Project *p,int i,int frame,int cargoId){
    Beat b;Route r;
    return prepare(p,i,frame,cargoId,0,FALSE,NULL,&b,&r);
}
static BOOL recordHaul(Project *p,Beat b,Route r){
    b.last=b.first+intervals(&b,&r,p->fps);
    if(b.last>=60*p->fps)return FALSE;
    r.carry.seconds=(float)(b.last-b.first)/p->fps;
    int j=p->drama.count;
    p->drama.beats[j]=b;p->routes[j]=r;p->reactions[j]=(Reaction){0};p->drama.count++;
    if(p->frames<=b.last){
        if(p->cut==p->frames)p->cut=b.last+1;
        if(p->night==p->frames)p->night=b.last+1;
        if(p->fog==p->frames)p->fog=b.last+1;
        p->frames=b.last+1;
    }
    return TRUE;
}

BOOL planHaul(Project *p,int i,int frame,int cargoId,int benchId,WCHAR *error){
    Beat b;Route r;
    return prepare(p,i,frame,cargoId,benchId,FALSE,error,&b,&r)&&recordHaul(p,b,r);
}

static BOOL closePose(Pose a,Pose b){
    return squared(a.position,b.position)<.000001f&&a.angle==b.angle;
}
static float opposite(float angle){return angle>180?angle-180:angle+180;}
static Brace braceProfiles(const Project *p,int i,int j,int assist){
    Brace a={.assist=assist};
    for(int k=0;k<2;k++){
        int n=k?j:i;
        const Shape *s=&p->profiles[n].shape;
        int slim=p->obj[n].appearance;
        a.height[k]=s->height?s->height/180.f:(slim?.949f:1);
        a.width[k]=s->build?.0096f*s->build:(slim?.91f:1);
    }
    return a;
}
static BOOL eligibleSpot(const Footing *f,const Route *r){
    float diff=f->height-r->carry.height;
    return f->offset.x>=-.075f&&f->offset.x<=.075f&&f->offset.y>=-2&&f->offset.y<=-.82f&&
        f->offset.z==0&&diff>=-.14f&&diff<=.14f;
}
static BOOL validSkid(const Project *p,const Beat *b,const Route *r,int box){
    const Footing *f=&r->carry.skid;
    Vec d=turn(sub(b->to.position,b->from.position),-b->from.angle);
    if(r->count||squared(d,vec(2,0,0))>.000001f||r->carry.mass>r->carry.capacity||
       f->wet!=p->obj[box].appearance||(U32)f->assist>1)return FALSE;
    if(f->peer){
        int k=findObject(p,f->peer);
        if(!actorReady(p,k)||f->peer==b->actor||!eligibleSpot(f,r))return FALSE;
        Brace a=braceProfiles(p,findObject(p,b->actor),k,f->assist);
        if(f->width!=a.width[1]||f->height!=a.height[1])return FALSE;
    }else if(f->assist||f->width!=1||f->height!=1||dot(f->offset,f->offset)!=0)return FALSE;
    Skid s=skidAt(r,4);
    return f->release==s.release&&(dropped(r)?s.release>0&&s.box.rest:!s.release);
}
BOOL planSkid(Project *p,int i,int frame,int cargoId,int peerId,BOOL assist,WCHAR *error){
    Beat b;Route r;
    if(!prepare(p,i,frame,cargoId,0,TRUE,error,&b,&r))return FALSE;
    Vec d=turn(sub(b.to.position,b.from.position),-b.from.angle);
    if(r.count||squared(d,vec(2,0,0))>.000001f||r.carry.mass>r.carry.capacity)
        return fail(error,L"打滑排演需要能提起的箱子、右侧两米的空工作台和笔直通道。用 Ctrl+4 布置。");
    Vec mid=haulPath(&b,&r,.5f).position;
    Footing f={.height=1,.width=1,.wet=p->obj[findObject(p,b.target)].appearance};
    for(int k=0;k<p->count;k++){
        int id=p->obj[k].id;
        if(i==k||!actorReady(p,k)||(peerId&&id!=peerId)||seatAt(p,id,frame))continue;
        Pose a=stagePose(p,p->obj+k,frame,NULL);
        if(a.angle!=b.from.angle)continue;
        Brace pair=braceProfiles(p,i,k,assist);
        Footing test={.peer=id,.assist=assist,.wet=f.wet,.width=pair.width[1],.height=pair.height[1],
            .offset=turn(sub(a.position,mid),-b.from.angle)};
        if(eligibleSpot(&test,&r)&&(!f.peer||test.offset.y>f.offset.y))f=test;
    }
    if((peerId||assist)&&!f.peer)
        return fail(error,L"请在通道中点正后方 0.82 至 2 米处安排同向站立的同伴，身高差不超过 25 厘米。");
    r.carry.skid=f;
    r.carry.skid.release=skidAt(&r,4).release;
    r.cushion=(float)(r.carry.skid.release?SKID_LOST:SKID_HELD);
    Project *trial=allocate(sizeof *trial);*trial=*p;
    BOOL ok=recordHaul(trial,b,r)&&validProject(trial);
    if(ok)*p=*trial;
    release(trial);
    return ok||fail(error,L"请检查落箱、撤步和同伴跨步的空间，以及镜头剩余时长。");
}
static Pose bracePartner(Pose pose,const Brace *pair){
    pose.position=add(pose.position,turn(vec(0,handGap(pair),0),pose.angle));
    pose.angle=opposite(pose.angle);
    return pose;
}
// A static side panel must cover the whole hand envelope. Its local
// normal may be either horizontal object axis. Never borrow infinite
// support from short props, moving scenery or a back wall.
static void findSideWall(const Project *p,Brace *pair,Pose mark){
    if(!pair->level)return;
    float sign=pair->mirror?-1.f:1.f;
    for(int i=0;i<p->count;i++){
        const Object *o=p->obj+i;
        if(o->type!=BOX||o->count||o->walk)continue;
        Vec at=turn(sub(o->base.position,mark.position),-mark.angle);
        Vec axis=turn(vec(1,0,0),o->base.angle-mark.angle);
        BOOL swap=axis.x*axis.x<.00000001f;
        if(!swap&&axis.y*axis.y>.00000001f)continue;
        float half=.5f*(swap?o->size.x:o->size.y);
        float distance=sign*at.x-.5f*(swap?o->size.y:o->size.x);
        if(distance<.62f||distance>.735f||at.y-half>-.85f||at.y+half<.52f||
            at.z>.92f*pair->height[0]||at.z+o->size.z<1.52f*pair->height[0])continue;
        if(!pair->wallId||distance<sign*pair->wall){
            pair->wallId=o->id;pair->wall=sign*distance;
        }
    }
}
// Sample the actual catch shoe. Its landing target is chosen before the
// sole touches the floor so the material does not influence this query.
static float landingGrip(const Project *p,Brace pair,Pose mark){
    if(!pair.level||pair.event==PARTNER_PULL)return 0;
    pair.soleGrip=0;
    const struct Recovery *f=&exchangeAt(&pair,.65f)->balance;
    if(!f->active)return .72f;
    mark.position=add(mark.position,turn(f->goal,mark.angle));
    mark.angle+=f->landYaw;
    return soleTraction(p,mark,0,pair.width[0]);
}
BOOL validBrace(const Project *p,int j){
    const Beat *b=p->drama.beats+j;
    const Route *r=p->routes+j;
    int i=findObject(p,b->actor),other=findObject(p,b->target);
    if(j<2||!actorReady(p,i)||!actorReady(p,other)||i==other||r->count||r->cushion||
       (U32)r->brace.assist>1||(U32)r->brace.slick>(U32)r->brace.assist||
       (U32)r->brace.event>PREPARED_PUSH||(U32)r->brace.mirror>1||
       (r->brace.event&&!r->brace.assist)||(r->brace.mirror&&!r->brace.event)||
       b->last-b->first!=BRACE_SECONDS*p->fps||
       (U32)r->brace.level>3||(r->brace.level&&(!r->brace.event||r->brace.event>OFF_AXIS_HIT))||
       b->from.pose||b->to.pose)return FALSE;
    Brace pair=braceProfiles(p,i,other,r->brace.assist);
    float diff=pair.height[1]-pair.height[0];
    if(pair.assist&&(diff<-.16f||diff>.16f))return FALSE;
    for(int k=0;k<2;k++){
        const Beat *walk=b-2+k;
        if(pair.width[k]!=r->brace.width[k]||pair.height[k]!=r->brace.height[k]||
           (walk->action!=APPROACH&&walk->action!=FACE_ACTOR)||walk->actor!=(k?b->target:b->actor)||
           walk->last+1!=walk[1].first||walk->to.pose||
           !closePose(walk->to,k?bracePartner(b->from,&r->brace):b->from))return FALSE;
    }
    pair.mirror=r->brace.mirror;pair.level=r->brace.level;
    findSideWall(p,&pair,b->from);
    if(pair.wallId!=r->brace.wallId||pair.wall!=r->brace.wall)return FALSE;
    if(r->brace.soleGrip&&landingGrip(p,pair,b->from)!=r->brace.soleGrip)return FALSE;
    return closePose(b->to,recoveredMark(b->from,&r->brace));
}
// Set the starting marks before the change of balance. The same three
// beats, including both approach paths, are used for the control shot.
BOOL planBrace(Project *p,int subject,int partnerId,int frame,BOOL assist,WCHAR *error){
    return planExchange(p,subject,partnerId,frame,assist,STEADY,0,error);
}
BOOL planExchange(Project *p,int subject,int partnerId,int frame,BOOL assist,int event,int mirror,WCHAR *error){
    return planEffort(p,subject,partnerId,frame,assist,event,mirror,0,error);
}
BOOL planEffort(Project *p,int subject,int partnerId,int frame,BOOL assist,int event,int mirror,int level,WCHAR *error){
    int n=p->drama.count;
    if((U32)level>3||(level&&(!assist||event<PARTNER_PUSH||event>OFF_AXIS_HIT))||
       !actorReady(p,subject)||frame<0||frame>=60*p->fps||n>BEATS-3||
       (n&&p->drama.beats[n-1].last>=frame)||seatAt(p,p->obj[subject].id,frame))
        return fail(error,L"请选择站立演员，在排演末尾给走位和失衡动作留出时间。");
    Pose mark=stagePose(p,p->obj+subject,frame,NULL),other={0};
    int peer=-1;
    float best=16.0001f;
    for(int i=0;i<p->count;i++){
        if(i==subject||!actorReady(p,i)||(partnerId&&p->obj[i].id!=partnerId)||seatAt(p,p->obj[i].id,frame))continue;
        Pose a=stagePose(p,p->obj+i,frame,NULL);
        float d=squared(a.position,mark.position);
        if(d<best&&a.position.z==mark.position.z){peer=i;other=a;best=d;}
    }
    if(peer<0)return fail(error,L"需要同一平地上四米内的另一位站立演员。两位演员须保持原比例。");
    Brace pair=braceProfiles(p,subject,peer,assist);
    pair.event=event;pair.mirror=mirror;
    float diff=pair.height[1]-pair.height[0];
    if(assist&&(diff<-.16f||diff>.16f))return fail(error,L"双手搀扶要求两位演员的身高差不超过 28 厘米。");
    mark.angle=stageHeading(mark.position,other.position,mark.angle);mark.pose=0;
    pair.level=level;findSideWall(p,&pair,mark);
    pair.soleGrip=landingGrip(p,pair,mark);
    Project *trial=allocate(sizeof *trial);*trial=*p;
    BOOL ok=TRUE;
    for(int k=0;k<2&&ok;k++){
        Beat *step=trial->drama.beats+n+k;
        ok=teamWalk(trial,k?peer:subject,k?bracePartner(mark,&pair):mark,frame,step,trial->routes+n+k);
        if(ok){
            trial->reactions[n+k]=(Reaction){0};
            frame=step->last+1;trial->drama.count++;
        }
    }
    int last=frame+BRACE_SECONDS*p->fps;
    if(ok&&last<60*p->fps){
        trial->drama.beats[n+2]=(Beat){p->obj[subject].id,p->obj[peer].id,STUMBLE,frame,last,mark,recoveredMark(mark,&pair)};
        trial->routes[n+2]=(Route){.brace=pair};
        trial->reactions[n+2]=(Reaction){0};
        trial->drama.count++;
        if(last>=p->frames){
            if(p->night==p->frames)trial->night=last+1;
            if(p->fog==p->frames)trial->fog=last+1;
            if(p->cut==p->frames)trial->cut=last+1;
            trial->frames=last+1;
        }
        ok=validProject(trial);
        if(ok)*p=*trial;
    }else ok=FALSE;
    release(trial);
    return ok||fail(error,L"两人无法安全就位。请给前跨、撤步及两侧手臂留出空地，检查镜头时长。");
}
// Validate all numeric inputs before sampling any motion, even for an
// untrusted project. Positions are checked again after all tracks validate.
static Vec cornerOffset(const TeamLift *t,float heading){
    // Finish most of the fore/aft change before the near actor reaches
    // the bench corner. The other carrier follows the very same curve.
    if(!t->alignment)return vec(0,0,0);
    Vec axis=turn(vec(0,1,0),heading);
    return mul(axis,clamp(.65f*dot(axis,sub(t->end,t->start)),-.16f,.16f));
}
BOOL validTeam(const Project *p,int j){
    const Beat *b=p->drama.beats+j;
    const Route *r=p->routes+j;
    const TeamLift *t=&r->team;
    int cargo=findObject(p,b->target),table=findObject(p,t->bench);
    if(r->count||r->cushion||t->peer==b->actor||(U32)t->strategy>TEAM_INDEPENDENT||
       t->approaches!=2||j<2||table<0||p->obj[table].type!=WORKBENCH||
       cargo<0||p->obj[cargo].type!=CARGO||p->obj[cargo].base.pose!=t->mass||
       !(t->mass>=1&&t->mass<=40)||t->start.z!=t->end.z||
       !(squared(t->start,t->end)<=10.24f&&squared(t->start,t->end)>.25f)||
       !(squared(t->end,p->obj[table].base.position)<.000001f)||
       !(t->alignment>=-TEAM_ALIGNMENT&&t->alignment<=TEAM_ALIGNMENT))return FALSE;
    if(squared(t->bow,cornerOffset(t,p->obj[table].base.angle))!=0)return FALSE;
    float start=p->obj[table].base.angle-t->alignment;
    float a=b->from.angle-start,d=b->from.angle-opposite(start);
    if(!(a*a<.000001f||d*d<.000001f))return FALSE;
    for(int k=0;k<2;k++){
        int id=k?t->peer:b->actor,index=findObject(p,id);
        if(!actorReady(p,index))return FALSE;
        Route test={0};parameters(p,index,&test);
        const Beat *walk=b-2+k;
        if(test.carry.capacity!=t->capacity[k]||test.carry.height!=t->height[k]||
           (walk->action!=APPROACH&&walk->action!=FACE_ACTOR)||walk->actor!=id||
           walk->last+1!=walk[1].first||!closePose(walk->to,teamActor(b,r,id,0)))return FALSE;
    }
    Route expected=*r;
    // EHP5 routes recorded before protective contacts have a zero mask.
    // Recheck their original braking rule, endpoint and duration without
    // moving later beats. Newly staged lifts always test both actors.
    teamFooting(p,b,&expected,t->crossing.knees!=0||t->strategy==TEAM_INDEPENDENT);
    if(!sameFooting(&expected.team.crossing,&t->crossing))return FALSE;
    return closePose(b->from,teamActor(b,r,b->actor,0))&&closePose(b->to,teamActor(b,r,b->actor,1))&&
        t->seconds==(float)(b->last-b->first)/p->fps&&t->seconds==teamDuration(t,p->fps)&&teamPossible(t);
}
static BOOL scheduleTeam(Project *p,int lead,int peerId,int cargoId,int frame,int strategy,WCHAR *error){
    int n=p->drama.count;
    if(!actorReady(p,lead)||frame<0||frame>=60*p->fps||n>BEATS-3||
       (n&&p->drama.beats[n-1].last>=frame)||seatAt(p,p->obj[lead].id,frame))
        return fail(error,L"请选中站立演员，在已有表演后为两段走位和一次合抬留出时间。");
    Pose self=stagePose(p,p->obj+lead,frame,NULL),box={0};
    float best=16.01f;
    int cargo=-1,peer=-1;
    for(int i=0;i<p->count;i++){
        const Object *o=p->obj+i;
        if(o->type!=CARGO||(cargoId&&o->id!=cargoId))continue;
        Pose a=placedCargo(p,o,frame);
        float d=squared(self.position,a.position);
        if(d<best&&a.position.z==self.position.z){cargo=i;box=a;best=d;}
    }
    if(cargo<0)return fail(error,L"请在演员附近放置落地的箱子，也可在失手落箱后继续排演。");
    Pose other={0};
    best=25.01f;
    for(int i=0;i<p->count;i++){
        const Object *o=p->obj+i;
        if(i==lead||!actorReady(p,i)||(peerId&&o->id!=peerId)||seatAt(p,o->id,frame))continue;
        Pose a=stagePose(p,o,frame,NULL);
        float d=squared(box.position,a.position);
        if(d<best&&a.position.z==box.position.z){best=d;peer=i;other=a;}
    }
    if(peer<0)return fail(error,L"需要另一名在同一平地、五米内且保持原比例的站立演员。");
    Beat b={.actor=p->obj[lead].id,.target=p->obj[cargo].id,.action=TEAM_LIFT};
    Route r={0};
    TeamLift *t=&r.team;
    t->approaches=2;t->strategy=strategy;t->start=box.position;
    t->peer=p->obj[peer].id;t->mass=box.pose;
    Vec d=turn(vec(0,TEAM_STAND,0),box.angle),a=add(box.position,d),c=sub(box.position,d);
    float forward=root(squared(self.position,c))+root(squared(other.position,a));
    float reverse=root(squared(self.position,a))+root(squared(other.position,c));
    b.from.angle=forward<=reverse?box.angle:opposite(box.angle);
    b.from=teamActor(&b,&r,b.actor,0);
    for(int k=0;k<2;k++){
        int i=k?peer:lead,j=p->drama.count;
        Route profile={0};parameters(p,i,&profile);
        t->capacity[k]=profile.carry.capacity;t->height[k]=profile.carry.height;
        Beat *step=p->drama.beats+j;
        if(!teamWalk(p,i,teamActor(&b,&r,p->obj[i].id,0),frame,step,p->routes+j)){
            return fail(error,L"无法走到箱子两侧，请检查走位路线、身后空间和镜头剩余时间。");
        }
        p->reactions[j]=(Reaction){0};p->drama.count++;
        frame=step->last+1;
    }
    b.first=frame;
    int j=p->drama.count;
    best=10.2401f;
    Route chosen={0};
    Beat final={0};
    for(int i=0;i<p->count;i++){
        const Object *o=p->obj+i;
        if(o->type!=WORKBENCH||o->base.position.z!=box.position.z)continue;
        float angle=o->base.angle-box.angle;
        if(angle< -TEAM_ALIGNMENT||angle>TEAM_ALIGNMENT)continue;
        float gap=squared(box.position,o->base.position);
        if(gap>=best||gap<=.25f||benchOccupied(p,o->base.position,frame-1))continue;
        t->bench=o->id;t->end=o->base.position;t->alignment=angle;
        t->bow=cornerOffset(t,o->base.angle);
        teamFooting(p,&b,&r,TRUE);
        t->seconds=teamDuration(t,p->fps);
        b.last=frame+(int)(t->seconds*p->fps+.5f);
        b.to=teamActor(&b,&r,b.actor,1);
        if(b.last>=60*p->fps)continue;
        if(!teamPossible(t))return fail(error,L"当前两人的承重或扶稳余量不足。请减轻箱重或调整演员。");
        p->drama.beats[j]=b;p->routes[j]=r;p->reactions[j]=(Reaction){0};
        if(teamClear(p,j)){best=gap;chosen=r;final=b;}
    }
    if(!chosen.team.bench)return fail(error,L"需要 3.2 米内朝向相差不超过 6 度的空台、两侧可通行的直线路径和足够的镜头时间。");
    p->drama.beats[j]=final;p->routes[j]=chosen;p->drama.count++;
    if(final.last+1>p->frames){
        if(p->night==p->frames)p->night=final.last+1;
        if(p->fog==p->frames)p->fog=final.last+1;
        if(p->cut==p->frames)p->cut=final.last+1;
        p->frames=final.last+1;
    }
    if(!validProject(p))return fail(error,L"合抬路线或站位与已有排演冲突。");
    return TRUE;
}
BOOL planTeam(Project *p,int lead,int peerId,int cargoId,int frame,int strategy,WCHAR *error){
    // Walking, reaching and lifting are one undo step. Never leave either
    // participant halfway through the approach on failure.
    Project *trial=allocate(sizeof *trial);*trial=*p;
    BOOL ok=scheduleTeam(trial,lead,peerId,cargoId,frame,strategy,error);
    if(ok)*p=*trial;
    release(trial);return ok;
}
