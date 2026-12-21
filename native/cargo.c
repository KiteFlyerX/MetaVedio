#include "cargo.h"
#include "haul.h"
#include "slip.h"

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
        if(b->action!=HAUL||b->target!=o->id||frame<b->first)continue;
        const Route *r=p->routes+j;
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
    for(int k=0;k<j;k++){
        const Beat *prev=p->drama.beats+k;
        if(prev->action==HAUL&&prev->target==b->target){
            if(dropped(p->routes+k))return FALSE;
            old.position=station(prev->to,.80f);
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
