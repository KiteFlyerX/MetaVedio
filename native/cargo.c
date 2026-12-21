#include "cargo.h"
#include "haul.h"
#include "slip.h"
#include "team.h"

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
        dropped(r)?2.5f+.5f*walk+3.6f:5.f+walk+pauseLength(r);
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
            break;
        }
        if(b->action!=HAUL)continue;
        float u=clamp((float)(frame-b->first)/(b->last-b->first),0,1);
        float freeTime=looseAge(r,u);
        if(freeTime>=0){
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
       r->cushion!=gripResult(r,p->obj[box].appearance)||
       r->carry.seconds!=(float)(b->last-b->first)/p->fps||intervals(b,r,p->fps)!=b->last-b->first)return FALSE;
    // Prior beats have been validated, later beats may still contain invalid data.
    Pose old=p->obj[box].base;
    for(int k=j-1;k>=0;k--){
        const Beat *prev=p->drama.beats+k;
        if(prev->action==TEAM_LIFT&&prev->target==b->target){
            old.position=add(p->routes[k].team.end,vec(0,0,.80f));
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
static BOOL prepare(const Project *p,int i,int frame,int cargoId,int benchId,WCHAR *error,Beat *beat,Route *route){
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
            r.cushion=gripResult(&r,o->appearance);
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
    if(dropped(&r)&&!haulClear(p,i,&b,&r))
        return fail(error,L"失手时没有足够的落箱或后退空间，请移开附近障碍。");
    *beat=b;*route=r;return TRUE;
}
BOOL canHaul(const Project *p,int i,int frame,int cargoId){
    Beat b;Route r;
    return prepare(p,i,frame,cargoId,0,NULL,&b,&r);
}
BOOL planHaul(Project *p,int i,int frame,int cargoId,int benchId,WCHAR *error){
    Beat b;Route r;
    if(!prepare(p,i,frame,cargoId,benchId,error,&b,&r))return FALSE;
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

static BOOL closePose(Pose a,Pose b){
    return squared(a.position,b.position)<.000001f&&a.angle==b.angle;
}
static float opposite(float angle){return angle>180?angle-180:angle+180;}
// Validate all numeric inputs before sampling any motion, even for an
// untrusted project. Positions are checked again after all tracks validate.
BOOL validTeam(const Project *p,int j){
    const Beat *b=p->drama.beats+j;
    const Route *r=p->routes+j;
    const TeamLift *t=&r->team;
    int cargo=findObject(p,b->target),table=findObject(p,t->bench);
    if(r->count||r->cushion||t->peer==b->actor||(U32)t->challenge>1||
       t->approaches!=2||j<2||table<0||p->obj[table].type!=WORKBENCH||
       cargo<0||p->obj[cargo].type!=CARGO||p->obj[cargo].base.pose!=t->mass||
       !(t->mass>=1&&t->mass<=40)||t->start.z!=t->end.z||
       !(squared(t->start,t->end)<=10.24f&&squared(t->start,t->end)>.25f)||
       !(squared(t->end,p->obj[table].base.position)<.000001f)||
       p->obj[table].base.angle!=p->obj[cargo].base.angle||
       (b->from.angle!=p->obj[cargo].base.angle&&b->from.angle!=opposite(p->obj[cargo].base.angle)))return FALSE;
    for(int k=0;k<2;k++){
        int id=k?t->peer:b->actor,index=findObject(p,id);
        if(!actorReady(p,index))return FALSE;
        Route test={0};parameters(p,index,&test);
        const Beat *walk=b-2+k;
        if(test.carry.capacity!=t->capacity[k]||test.carry.height!=t->height[k]||
           (walk->action!=APPROACH&&walk->action!=FACE_ACTOR)||walk->actor!=id||
           walk->last+1!=walk[1].first||!closePose(walk->to,teamActor(b,r,id,0)))return FALSE;
    }
    return closePose(b->from,teamActor(b,r,b->actor,0))&&closePose(b->to,teamActor(b,r,b->actor,1))&&
        t->seconds==(float)(b->last-b->first)/p->fps&&t->seconds==teamDuration(t,p->fps)&&teamPossible(t);
}
static BOOL scheduleTeam(Project *p,int lead,int peerId,int cargoId,int frame,BOOL challenge,WCHAR *error){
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
    t->approaches=2;t->challenge=challenge;t->start=box.position;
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
        if(o->type!=WORKBENCH||o->base.angle!=box.angle||o->base.position.z!=box.position.z)continue;
        float gap=squared(box.position,o->base.position);
        if(gap>=best||gap<=.25f||benchOccupied(p,o->base.position,frame-1))continue;
        t->bench=o->id;t->end=o->base.position;
        t->seconds=teamDuration(t,p->fps);
        b.last=frame+(int)(t->seconds*p->fps+.5f);
        b.to=teamActor(&b,&r,b.actor,1);
        if(b.last>=60*p->fps)continue;
        if(!teamPossible(t))return fail(error,L"当前两人的承重或扶稳余量不足。请减轻箱重或调整演员。");
        p->drama.beats[j]=b;p->routes[j]=r;p->reactions[j]=(Reaction){0};
        if(teamClear(p,j)){best=gap;chosen=r;final=b;}
    }
    if(!chosen.team.bench)return fail(error,L"需要 3.2 米内同向空台、两侧可通行的直线路径和足够的镜头时间。");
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
BOOL planTeam(Project *p,int lead,int peerId,int cargoId,int frame,BOOL challenge,WCHAR *error){
    // Walking, reaching and lifting are one undo step. Never leave either
    // participant halfway through the approach on failure.
    Project *trial=allocate(sizeof *trial);*trial=*p;
    BOOL ok=scheduleTeam(trial,lead,peerId,cargoId,frame,challenge,error);
    if(ok)*p=*trial;
    release(trial);return ok;
}
