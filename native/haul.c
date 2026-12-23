#include "skid.h"
#include "haul.h"
#include "slip.h"
#include "team.h"
#include "brace.h"
#include "cargo.h"

// All planning is in metres in the actor's initial frame. Facing is fixed,
// so translating each footprint along a segment is a continuous 2D test.
enum { HULLS=2*(OBJECTS+3*CAFE_TABLES+10), NODES=1+8*HULLS };
enum { BODY, LOAD, LANDING };
typedef struct {
    Vec center,axis;
    float x,y,rx,ry,hx,hy;
    int part;
} Hull;
typedef struct {
    Vec point;
    float cost,remaining;
    int prev,closed;
} Node;
typedef struct {
    Pose origin;
    Vec goal,body,load;
    Pose quay;
    Vec halfQuay;
    Hull hull[HULLS];
    Node node[NODES];
    int count,n;
    int partner,footprint;
} Plan;

static float absolute(float x){return x<0?-x:x;}
static float distance(Vec a,Vec b){Vec d=sub(a,b);return root(dot(d,d));}
static Vec local(const Plan *map,Vec p){
    return turn(sub(p,map->origin.position),-map->origin.angle);
}
static Vec worldPoint(const Plan *map,Vec v){
    return add(map->origin.position,turn(v,map->origin.angle));
}
// Expand a prop separately for the actor and for the box, with a vertical
// overlap test. A table below the raised box still blocks the actor.
static void obstacle(Plan *map,Vec center,float yaw,float x,float y,float top){
    Vec axis=turn(vec(1,0,0),yaw);
    float c=absolute(axis.x),s=absolute(axis.y);
    for(int cargo=0;cargo<=1;cargo++){
        if(map->footprint&&cargo)continue;
        Vec pad=cargo?map->load:map->body;
        if(top<=((cargo||map->footprint==3||map->footprint==6)?.8005f:.04f)||center.z>pad.z)continue;
        Hull *h=&map->hull[map->count++];
        h->center=center;h->center.z=0;h->axis=axis;
        h->part=cargo?(top<.95f?LANDING:LOAD):BODY;
        if(cargo)h->center.y-=.37f;
        h->x=x;h->y=y;
        // Projections on both pairs of separating axes.
        h->rx=pad.x+x*c+y*s;h->ry=pad.y+x*s+y*c;
        h->hx=x+pad.x*c+pad.y*s;h->hy=y+pad.y*c+pad.x*s;
    }
}
static BOOL slab(float a,float d,float r,float *lo,float *hi){
    if(absolute(d)<.000001f)return absolute(a)<=r;
    float t=(-r-a)/d,u=(r-a)/d;
    if(t>u){float swap=t;t=u;u=swap;}
    if(t>*lo)*lo=t;
    if(u<*hi)*hi=u;
    return *lo<=*hi;
}
static BOOL clear(const Plan *map,Vec start,Vec end,BOOL loadOnly){
    Vec d=sub(end,start);
    // Each node is checked once. Segments stay within this convex deck.
    if(map->halfQuay.x>0){
        Vec a=turn(sub(end,map->quay.position),-map->quay.angle);
        float c=absolute(cosine(map->quay.angle*DEG)),s=absolute(sine(map->quay.angle*DEG));
        for(int j=loadOnly?1:0;j<=(map->footprint?0:1);j++){
            Vec pad=j?map->load:map->body;
            if(j)a=add(a,turn(vec(0,.37f,0),-map->quay.angle));
            if(absolute(a.x)+pad.x*c+pad.y*s>map->halfQuay.x||
               absolute(a.y)+pad.x*s+pad.y*c>map->halfQuay.y)return FALSE;
        }
    }
    for(int i=0;i<map->count;i++){
        const Hull *h=map->hull+i;
        if(loadOnly?h->part==BODY:h->part==LANDING)continue;
        Vec a=sub(start,h->center),axis=h->axis;
        float lo=0,hi=1;
        if(slab(a.x,d.x,h->rx,&lo,&hi)&&slab(a.y,d.y,h->ry,&lo,&hi)&&
           slab(dot(a,axis),dot(d,axis),h->hx,&lo,&hi)&&
           slab(cross(axis,a).z,cross(axis,d).z,h->hy,&lo,&hi))return FALSE;
    }
    return TRUE;
}
static void district(Plan *map,Pose quay,Vec scale,Vec center,float x,float y){
    Vec v=vec(center.x*scale.x,center.y*scale.y,0);
    obstacle(map,add(quay.position,turn(v,quay.angle)),quay.angle,x*scale.x,y*scale.y,3);
}
static void harbor(Plan *map,Pose quay,Vec scale){
    // Keep both footprints within the walkable quay and off the kerb.
    BOOL raised=quay.position.z<-.05f*scale.z;
    float left=raised?-3.8f:-1.81f,right=raised?-2.14f:2.26f;
    Vec offset=vec((left+right)*.5f*scale.x,12.5f*scale.y,0);
    map->quay=quay;
    map->quay.position=add(quay.position,turn(offset,quay.angle));
    map->halfQuay=vec((right-left)*.5f*scale.x,27.5f*scale.y,0);
    for(int j=0;j<CAFE_TABLES;j++)district(map,quay,scale,vec(-2.68f,cafeY(j),0),.435f,.435f);
    for(int j=0;j<CAFE_TABLES*2;j++)district(map,quay,scale,cafeChair(j),.22f,.22f);
    for(int j=0;j<4;j++)district(map,quay,scale,vec(-2.19f,1.32f+8.8f*j,0),.185f,.185f);
    for(int j=0;j<6;j++)district(map,quay,scale,vec(2.8f,-2.26f+8.05f*j,0),.185f,.185f);
}
static float stature(const Project *p,int i){
    int cm=p->profiles[i].shape.height;
    return p->obj[i].size.z*(cm?.01f*cm:1.8f)+.04f;
}
static BOOL prepare(Plan *map,const Project *p,int actor,int cargoId,int frame,int last){
    const Object *self=p->obj+actor;
    int build=p->profiles[actor].shape.build;
    // Reserve 3 cm for rounding a bend, plus 3 cm for load lag.
    map->body=vec(.28f*self->size.x*(build?.0096f*build:1)+.03f,.25f*self->size.y+.03f,stature(p,actor));
    if(map->footprint==1)map->body=vec(.282f,.282f,stature(p,actor));
    if(map->footprint>=2)map->body=vec(.384f,.263f,1.34f);
    if(map->footprint==4)map->body=vec(.57f,.22f,stature(p,actor));
    if(map->footprint==5)map->body=vec(.47f,.295f,1.34f);
    // Bound the rotating rectangle and the small bow in each actor's
    // path while correcting a case yaw of at most six degrees.
    if(map->footprint==6)map->body=vec(.411f,.302f,1.34f);
    if(map->footprint==7)map->body=vec(.314f,.314f,stature(p,actor));
    // Toe rolls behind the pelvis. The outside palm and the hand reaching
    // over the rails need more room than the upright side-step.
    if(map->footprint==8)map->body=vec(.54f,.56f,stature(p,actor));
    map->load=vec(.425f,.21f,1.31f);
    for(int i=0;i<p->count;i++){
        const Object *o=p->obj+i;
        if(i==actor||o->id==cargoId||o->id==map->partner)continue;
        Pose pose=stagePose(p,o,frame,NULL);
        pose.position=local(map,pose.position);pose.angle-=map->origin.angle;
        Vec size=o->size;
        if(o->type==STREET){
            if(o->count>1||map->halfQuay.x>0)return FALSE;
            harbor(map,pose,size);
            continue;
        }
        float extent=o->type==ACTOR?.34f:o->type==CHAIR?.26f:.5f;
        float x=size.x*extent,y=size.y*extent;
        float height=o->type==ACTOR?stature(p,i):o->type==GROUND?0:size.z;
        Vec v=pose.position;
        float top=v.z+height;
        // Other actors hold their stage poses during this beat. For keyed
        // scenery include the swept envelope, even between keyframes.
        if(o->type!=ACTOR&&o->count>1&&o->keys[o->count-1].frame>frame){
            Vec low=v,high=v;
            BOOL rotates=FALSE;
            for(int j=0;j<o->count;j++){
                int f=o->keys[j].frame;
                if(f<=frame)continue;
                Pose key=stagePose(p,o,minI(f,last),NULL);
                Vec q=local(map,key.position);
                if(key.angle-map->origin.angle!=pose.angle)rotates=TRUE;
                if(q.x<low.x)low.x=q.x;
                if(q.y<low.y)low.y=q.y;
                if(q.z<low.z)low.z=q.z;
                if(q.x>high.x)high.x=q.x;
                if(q.y>high.y)high.y=q.y;
                if(q.z>high.z)high.z=q.z;
                if(f>=last)break;
            }
            // Future keys must not inflate a stationary rotated obstacle.
            if(rotates||distance(low,high)>0){
                v=mixV(low,high,.5f);v.z=low.z;top=high.z+height;
                float c=absolute(cosine(pose.angle*DEG)),s=absolute(sine(pose.angle*DEG));
                float reach=root(x*x+y*y),w=rotates?reach:x*c+y*s,d=rotates?reach:x*s+y*c;
                x=w+.5f*(high.x-low.x);y=d+.5f*(high.y-low.y);pose.angle=0;
            }
        }
        if(o->type==GROUND)v.z-=.05f*size.z;
        obstacle(map,v,pose.angle,x,y,top);
    }
    return TRUE;
}

// Revalidate the two approach polylines and three distinct swept volumes.
// During traversal a raised case clears a bench, while neither body can.
static BOOL teamPassage(const Project *p,const Beat *b,const Route *r,int actor,int ignore,
                    int partner,Pose start,Vec end,int footprint){
    Plan *map=allocate(sizeof *map);
    map->origin=start;map->partner=partner;map->footprint=footprint;
    BOOL ok=prepare(map,p,actor,ignore,b->first,b->last);
    Vec prev={0};
    BOOL turning=footprint==6||footprint==7;
    int count=turning?7:r?r->count:0;
    for(int i=0;ok&&i<=count;i++){
        Vec point=end;
        if(i<count){
            if(turning){
                float u=(i+1)*.125f;
                point=teamCenter(&r->team,u);
                if(footprint==7)point=add(point,turn(vec(0,-TEAM_STAND,0),start.angle+r->team.alignment*u));
            }else point=r->via[i];
        }
        Vec next=local(map,point);
        ok=clear(map,prev,next,FALSE);prev=next;
    }
    release(map);
    return ok;
}
BOOL braceClear(const Project *p,int j){
    const Beat *b=p->drama.beats+j;
    for(int k=0;k<2;k++){
        const Beat *walk=b-2+k;
        int actor=findObject(p,walk->actor);
        Pose prior=walk==p->drama.beats?atFrame(p->obj+actor,walk->first):
            stagePose(p,p->obj+actor,walk->first-1,NULL);
        Vec delta=sub(prior.position,walk->from.position);
        if(dot(delta,delta)>.000001f||prior.angle!=walk->from.angle||
           !teamPassage(p,walk,p->routes+j-2+k,actor,0,0,walk->from,walk->to.position,1))return FALSE;
        Pose start=walk->to;
        if(!k&&p->routes[j].brace.level){
            const Brace *pair=&p->routes[j].brace;
            if(!teamPassage(p,b,NULL,actor,pair->wallId,b->target,start,b->to.position,8))return FALSE;
            const Fall *fall=&exchangeAt(pair,3.4f)->balance.fall;
            if(fall->start)for(int i=0;i<2;i++){
                Vec hand=add(start.position,turn(fall->hand[i],start.angle));
                if(!teamPassage(p,b,NULL,actor,0,b->target,start,hand,12))return FALSE;
            }
        }
        Vec forward=turn(vec(0,1,0),start.angle);
        Vec end=add(start.position,mul(forward,k?.59f:.55f));
        if(k||p->routes[j].brace.event)start.position=sub(start.position,mul(forward,.32f));
        if(!teamPassage(p,b,NULL,actor,0,k?b->actor:b->target,start,end,4))return FALSE;
    }
    return TRUE;
}
BOOL teamClear(const Project *p,int j){
    const Beat *b=p->drama.beats+j;
    const Route *r=p->routes+j;
    const TeamLift *t=&r->team;
    int cargo=findObject(p,b->target);
    if(j<2||cargo<0)return FALSE;
    Pose box=placedCargo(p,p->obj+cargo,b->first-1);
    int table=findObject(p,t->bench);
    if(table<0||p->obj[table].base.angle-box.angle!=t->alignment)return FALSE;
    Vec diff=sub(box.position,t->start);
    if(dot(diff,diff)>.000001f||benchOccupied(p,t->end,b->first-1))return FALSE;
    for(int k=0;k<2;k++){
        const Beat *walk=b-2+k;
        int id=k?t->peer:b->actor,peer=k?b->actor:t->peer;
        int actor=findObject(p,id);
        if(actor<0)return FALSE;
        Pose before=walk==p->drama.beats?atFrame(p->obj+actor,walk->first):
            stagePose(p,p->obj+actor,walk->first-1,NULL);
        Vec shift=sub(before.position,walk->from.position);
        if(dot(shift,shift)>.000001f||before.angle!=walk->from.angle)return FALSE;
        Pose origin=walk->from;origin.angle=box.angle;
        if(!teamPassage(p,walk,r-2+k,actor,0,0,origin,walk->to.position,1))return FALSE;
        Pose start=teamActor(b,r,id,0),end=teamActor(b,r,id,1);
        if(t->crossing.knees){
            if(!teamPassage(p,b,NULL,actor,b->target,peer,end,end.position,8))return FALSE;
            Vec reach=add(end.position,turn(vec(0,.35f,0),end.angle));
            if(!teamPassage(p,b,NULL,actor,b->target,peer,end,reach,8))return FALSE;
        }
        if(!teamPassage(p,b,t->alignment?r:NULL,actor,b->target,peer,start,end.position,t->alignment?7:1))return FALSE;
    }
    int actor=findObject(p,b->actor);
    if(t->crossing.stride){
        // Both rails can dip below a tabletop during the protective step.
        // Check its whole swept interval including an overshoot allowance.
        int n=teamStrides(t),k=t->crossing.stride;
        Pose low=box;
        low.position=teamCenter(t,(float)k/n);
        Vec edge=teamCenter(t,(k+1.28f)/n);
        if(!teamPassage(p,b,NULL,actor,b->target,t->peer,low,edge,2))return FALSE;
        if(t->crossing.lower)return teamPassage(p,b,NULL,actor,b->target,t->peer,box,t->start,2)&&
            teamPassage(p,b,NULL,actor,b->target,t->peer,box,low.position,3);
    }
    return teamPassage(p,b,NULL,actor,b->target,t->peer,box,t->start,2)&&
           teamPassage(p,b,t->alignment?r:NULL,actor,b->target,t->peer,box,t->end,t->alignment?6:3);
}

// A convex prop expanded by another rectangle has at most eight corners.
// Each pair is the support of the four half-edges along an edge normal.
// Offset the corners by 2 mm to keep tangent edges clear of contact.
static void corners(Plan *map,const Hull *h){
    if(h->part==LANDING)return;
    Vec pad=h->part==LOAD?map->load:map->body;
    Vec e[]={vec(pad.x+.002f,0,0),vec(0,pad.y+.002f,0),mul(h->axis,h->x),
             mul(vec(-h->axis.y,h->axis.x,0),h->y)};
    Vec start=vec(0,0,0);
    for(int i=0;i<4;i++){
        Vec corner=start;
        for(int j=0;j<4;j++){
            float side=cross(e[i],e[j]).z;
            if(absolute(side)<.0000001f)side=dot(e[i],e[j]);
            corner=side<0?sub(corner,e[j]):add(corner,e[j]);
        }
        for(int sign=-1;sign<=1;sign+=2){
            Vec v=add(h->center,mul(corner,(float)sign));
            float remaining=distance(v,map->goal);
            if(distance(v,start)+remaining>5||!clear(map,v,v,FALSE))continue;
            int j=0;
            while(j<map->n&&distance(v,map->node[j].point)>.0001f)j++;
            if(j<map->n)continue;
            map->node[map->n++]=(Node){v,6,remaining,-1,0};
        }
    }
}
static BOOL endpoints(const Plan *map){
    Vec start=vec(0,0,0),goal=map->goal;
    Vec reach=vec(0,.18f,0); // Slide from carrying position to table centre.
    return clear(map,start,add(start,reach),TRUE)&&clear(map,goal,add(goal,reach),TRUE)&&
        clear(map,start,start,FALSE)&&clear(map,goal,goal,FALSE);
}
// A* on the visibility graph. Reject blocked destinations instead of
// stopping at the closest reachable cell and dropping a box in the air.
static BOOL search(Plan *map,Route *route){
    Vec start=vec(0,0,0),goal=map->goal;
    if(!endpoints(map))return FALSE;
    if(clear(map,start,goal,FALSE)){route->count=0;return TRUE;}
    map->node[0]=(Node){start,0,distance(start,goal),-1,0};map->n=1;
    for(int i=0;i<map->count;i++)corners(map,map->hull+i);
    for(;;){
        int best=-1;
        float score=6;
        for(int i=0;i<map->n;i++){
            Node *v=map->node+i;
            if(!v->closed&&v->cost+v->remaining<score){
                best=i;score=v->cost+v->remaining;
            }
        }
        if(best<0)return FALSE;
        Node *cur=map->node+best;
        cur->closed=1;
        if(clear(map,cur->point,goal,FALSE)){
            Vec via[VIA_POINTS-2];
            int count=0;
            for(int j=best;j!=0;j=map->node[j].prev){
                if(count>=COUNT(via))return FALSE;
                Vec v=worldPoint(map,map->node[j].point);
                if(absolute(v.x)>500||absolute(v.y)>500)return FALSE;
                via[count++]=v;
            }
            route->count=count;
            for(int j=0;j<count;j++)route->carry.path[j]=via[count-1-j];
            return TRUE;
        }
        for(int i=1;i<map->n;i++){
            Node *v=map->node+i;
            if(v->closed)continue;
            float cost=cur->cost+distance(cur->point,v->point);
            if(cost>=v->cost||cost+v->remaining>5)continue;
            if(clear(map,cur->point,v->point,FALSE)){v->cost=cost;v->prev=best;}
        }
    }
}
BOOL haulRoute(const Project *p,int actorIndex,int cargoId,int frame,Beat *b,Route *route){
    if(!p||!b||!route||(U32)p->count>OBJECTS||(U32)actorIndex>=(U32)p->count||
       p->obj[actorIndex].type!=ACTOR)return FALSE;
    int cargo=findObject(p,cargoId);
    if(cargo<0||p->obj[cargo].type!=CARGO||b->from.angle!=b->to.angle||
       b->from.position.z!=b->to.position.z||distance(b->from.position,b->to.position)>3.2f)return FALSE;
    Plan *map=allocate(sizeof *map);
    map->origin=b->from;map->goal=local(map,b->to.position);
    int last=b->last>frame?b->last:MAX_FRAMES-1;
    BOOL ok=prepare(map,p,actorIndex,cargoId,frame,last)&&search(map,route);
    release(map);
    return ok;
}
static BOOL skidClear(const Project *p,int actor,const Beat *b,const Route *r){
    const Footing *f=&r->carry.skid;
    Pose start=b==p->drama.beats?atFrame(p->obj+actor,b->first):stagePose(p,p->obj+actor,b->first-1,NULL);
    if(distance(start.position,b->from.position)>.001f||start.angle!=b->from.angle)return FALSE;
    Pose mid=haulPath(b,r,.5f);
    if(f->peer){
        int k=findObject(p,f->peer);
        if(k<0)return FALSE;
        Pose a=stagePose(p,p->obj+k,b->first,NULL);
        if(distance(a.position,add(mid.position,turn(f->offset,mid.angle)))>.001f||a.angle!=mid.angle)return FALSE;
        Vec end=add(a.position,turn(vec(0,skidAt(r,1).stride,0),a.angle));
        if(!teamPassage(p,b,NULL,k,b->target,b->actor,a,end,1))return FALSE;
    }
    Vec back=add(mid.position,turn(vec(0,-.30f,0),mid.angle));
    if(!teamPassage(p,b,NULL,actor,b->target,f->peer,mid,back,1))return FALSE;
    if(!dropped(r))return TRUE;
    // Reserve the footprint down to the floor even below bench height.
    // Clamp the envelope to the actual free-flight path, including bounce.
    float low=.37f,high=.37f;
    for(int j=(int)(f->release*240);j<=960;j++){
        Skid s=skidAt(r,j/240.f);
        if(!s.release)continue;
        if(absolute(s.box.center.x)>.09f)return FALSE;
        if(s.box.center.y<low)low=s.box.center.y;
        if(s.box.center.y>high)high=s.box.center.y;
        if(s.box.rest)break;
    }
    Pose a=mid;a.position=add(a.position,turn(vec(0,low,0),a.angle));
    Vec end=add(mid.position,turn(vec(0,high,0),mid.angle));
    return teamPassage(p,b,NULL,actor,b->target,0,a,end,5);
}
BOOL haulClear(const Project *p,int actorIndex,const Beat *b,const Route *route){
    if(!p||!b||!route||(U32)p->count>OBJECTS||(U32)actorIndex>=(U32)p->count||
       p->obj[actorIndex].type!=ACTOR||p->obj[actorIndex].id!=b->actor||b->last<=b->first||
       (U32)route->count>COUNT(route->carry.path))return FALSE;
    Plan *map=allocate(sizeof *map);
    map->origin=b->from;map->goal=local(map,b->to.position);
    BOOL ok=prepare(map,p,actorIndex,b->target,b->first,b->last)&&endpoints(map);
    if(ok&&skidding(route))ok=skidClear(p,actorIndex,b,route);
    else if(ok&&dropped(route)){
        // Reserve empty floor under the full handle span, plus the
        // recoil step. A dropped box may no longer pass above a table.
        Vec mid=local(map,haulPath(b,route,.5f).position);
        Vec foot=add(mid,vec(0,-.38f,0));
        float lo,hi;
        ok=landingSpan(route,&lo,&hi)&&clear(map,mid,foot,FALSE)&&
           clear(map,add(mid,vec(lo+map->body.x,.37f,0)),add(mid,vec(hi-map->body.x,.37f,0)),FALSE);
    }
    // Preserve the take. A newly available detour cannot clear the recorded leg.
    Vec a=vec(0,0,0);
    for(int i=0;ok&&i<=route->count;i++){
        Vec v=i<route->count?local(map,route->carry.path[i]):map->goal;
        ok=clear(map,a,v,FALSE);
        a=v;
    }
    release(map);
    return ok;
}
float haulLength(const Beat *b,const Route *route){
    float length=0;
    Vec p=b->from.position;
    for(int i=0;i<route->count;i++){
        Vec v=route->carry.path[i];
        length+=distance(p,v);p=v;
    }
    return length+distance(p,b->to.position);
}
Pose haulPath(const Beat *b,const Route *route,float u){
    if(u<=0)return b->from;
    if(u>=1)return b->to;
    Pose pose=b->from;
    float left=haulLength(b,route)*u;
    Vec a=b->from.position;
    for(int i=0;i<=route->count;i++){
        Vec v=i<route->count?route->carry.path[i]:b->to.position;
        float length=distance(a,v);
        // Blend around each corner with a quadratic tangent to both legs.
        // Each half stays within radius/4 of its leg, inside the 3 cm margin.
        float radius=0;
        Vec c=b->to.position;
        if(i<route->count){
            if(i+1<route->count)c=route->carry.path[i+1];
            radius=clamp(.45f*length,0,clamp(.45f*distance(v,c),0,.104f));
        }
        if(left<=length-radius){
            pose.position=mixV(a,v,length>0?left/length:0);
            return pose;
        }
        left-=length;
        if(radius>0&&left<radius){
            float t=.5f*(1+left/radius);
            Vec before=add(v,mul(unit(sub(a,v)),radius));
            Vec after=add(v,mul(unit(sub(c,v)),radius));
            pose.position=mixV(mixV(before,v,t),mixV(v,after,t),t);
            return pose;
        }
        a=v;
    }
    return b->to;
}

// Check playback against the physical footprints, independently of the
// planner's padded collision volumes. Turn the entire set with the actor.
static BOOL passage(Project *p,float angle){
    setup(p,0);
    Vec origin=vec(4,-1,0);
    insertObject(p,ACTOR,vec(0,0,0));
    int box=insertObject(p,CARGO,vec(0,.55f,.8f));
    insertObject(p,WORKBENCH,vec(0,.55f,0));
    insertObject(p,WORKBENCH,vec(2,.55f,0));
    insertObject(p,GROUND,vec(1,0,0));
    Object *prop=p->obj+insertObject(p,COLUMN,vec(1,0,0));
    for(int i=0;i<p->count;i++){
        Pose *pose=&p->obj[i].base;
        pose->position=add(origin,turn(pose->position,angle));pose->angle=angle;
    }
    int id=p->obj[box].id;
    Beat b={0};
    b.actor=p->obj[0].id;b.action=HAUL;b.target=id;
    b.from=b.to=p->obj[0].base;b.last=150;
    b.to.position=add(origin,turn(vec(2,0,0),angle));
    Route r={0};
    r.carry.pickup=3;r.carry.drop=4;r.carry.mass=14;r.carry.seconds=6;r.cushion=.8f;
    prop->size=vec(.26f,.26f,.03f);
    if(!haulRoute(p,0,id,0,&b,&r)||r.count||absolute(haulLength(&b,&r)-2)>.001f)return FALSE;
    prop->size.z=2;
    if(!haulRoute(p,0,id,0,&b,&r)||!r.count||r.count>8||!haulClear(p,0,&b,&r))return FALSE;
    float length=haulLength(&b,&r);
    if(length<=2||length>5)return FALSE;
    Vec last=origin;
    for(int i=0;i<=256;i++){
        Pose pose=haulPath(&b,&r,i/256.f);
        if(pose.angle!=angle||distance(last,pose.position)>length/256+.0001f)return FALSE;
        Vec v=turn(sub(pose.position,origin),-angle);
        if(absolute(v.x-1)<.41f&&absolute(v.y)<.38f)return FALSE;
        if(absolute(v.x-1)<.525f&&absolute(v.y+.37f)<.31f)return FALSE;
        last=pose.position;
    }
    if(distance(last,b.to.position)>.0001f)return FALSE;
    prop->type=BOX;prop->size=vec(.06f,9,2);prop->base.angle+=17;
    if(haulRoute(p,0,id,0,&b,&r)||haulLength(&b,&r)!=length)return FALSE;
    if(r.carry.pickup!=3||r.carry.drop!=4||r.carry.mass!=14||
       r.carry.seconds!=6||r.cushion!=.8f)return FALSE;
    // A shelf intersects just the raised box, then clears it from below.
    prop->size=vec(.18f,.1f,.06f);
    prop->base.position=add(origin,turn(vec(1,.5f,1.03f),angle));
    if(!haulRoute(p,0,id,0,&b,&r)||!r.count)return FALSE;
    prop->base.position.z=.85f;
    if(!haulRoute(p,0,id,0,&b,&r)||r.count)return FALSE;
    // This obstacle only touches the load when reaching onto the far bench.
    prop->base.position=add(origin,turn(vec(2,.69f,.91f),angle));
    if(haulRoute(p,0,id,0,&b,&r)||haulClear(p,0,&b,&r))return FALSE;
    // Do not let a moving wall cross the path between two clear keyframes.
    prop->size=vec(.05f,7,2);prop->base.angle=angle;
    Pose a=prop->base;
    a.position=add(origin,turn(vec(-4,0,0),angle));
    setKey(prop->keys,&prop->count,0,a,0);
    a.position=add(origin,turn(vec(6,0,0),angle));
    setKey(prop->keys,&prop->count,b.last,a,0);
    return !haulRoute(p,0,id,0,&b,&r);
}
static BOOL doorway(Project *p){
    setup(p,0);
    insertObject(p,ACTOR,vec(0,0,0));
    int id=p->obj[insertObject(p,CARGO,vec(0,.55f,.8f))].id;
    Beat b={0};
    Route r={0};
    b.to.position=vec(0,2,0);
    Object *left=p->obj+insertObject(p,BOX,vec(-2.35f,1.25f,0));
    Object *right=p->obj+insertObject(p,BOX,vec(2.35f,1.25f,0));
    left->size=right->size=vec(4,.05f,.8f);
    // A 70 cm opening passes the body. Raising the walls blocks the load.
    if(!haulRoute(p,0,id,0,&b,&r)||r.count)return FALSE;
    left->size.z=right->size.z=2;
    if(haulRoute(p,0,id,0,&b,&r))return FALSE;
    left->base.position.x=-2.45f;right->base.position.x=2.45f;
    if(!haulRoute(p,0,id,0,&b,&r)||r.count)return FALSE;
    insertObject(p,ACTOR,vec(0,1.25f,0));
    return !haulRoute(p,0,id,0,&b,&r);
}
static BOOL quayTests(Project *p){
    setup(p,0);
    insertObject(p,ACTOR,vec(-.7f,-1,0));
    int id=p->obj[insertObject(p,CARGO,vec(-.7f,-.45f,.8f))].id;
    insertObject(p,STREET,vec(0,0,0));
    Beat b={0};
    Route r={0};
    b.from=b.to=p->obj[0].base;
    if(!haulRoute(p,0,id,0,&b,&r)||haulLength(&b,&r)!=0)return FALSE;
    b.to.position.x=1.3f;
    if(!haulRoute(p,0,id,0,&b,&r)||r.count)return FALSE;
    b.to.position.x=2;
    if(haulRoute(p,0,id,0,&b,&r))return FALSE;
    b.to.position.x=1.3f;b.to.position.z=.1f;
    return !haulRoute(p,0,id,0,&b,&r);
}
static BOOL recorded(Project *p){
    setup(p,0);
    insertObject(p,ACTOR,vec(0,0,0));
    int box=insertObject(p,CARGO,vec(0,.55f,.8f));
    insertObject(p,WORKBENCH,vec(0,.55f,0));
    insertObject(p,WORKBENCH,vec(2,.55f,0));
    Beat *b=p->drama.beats;
    Route *r=p->routes;
    b->actor=p->obj[0].id;b->action=HAUL;b->target=p->obj[box].id;
    b->first=24;b->last=264;b->to.position=vec(2,0,0);
    r->carry.pickup=3;r->carry.drop=4;r->carry.mass=14;r->carry.capacity=24;
    r->carry.height=1;r->carry.seconds=10;
    p->frames=300;
    if(!haulRoute(p,0,b->target,b->first,b,r)||r->count)return FALSE;
    p->drama.count=1;
    if(!haulClear(p,0,b,r))return FALSE;
    Object *prop=p->obj+insertObject(p,COLUMN,vec(1,0,0));
    prop->size=vec(.25f,.25f,2);
    if(haulClear(p,0,b,r))return FALSE;
    Route detour=*r;
    if(!haulRoute(p,0,b->target,b->first,b,&detour)||!detour.count||
       !haulClear(p,0,b,&detour)||haulClear(p,0,b,r))return FALSE;
    // The pillar crosses the detour while leaving the straight line clear.
    prop->base.position=haulPath(b,&detour,.5f).position;
    if(!haulClear(p,0,b,r)||haulClear(p,0,b,&detour))return FALSE;
    // Keep the pillar clear during the take, then move it back one frame earlier.
    Pose blocked={vec(1,0,0),0,0},away={vec(1,-2,0),0,0};
    setKey(prop->keys,&prop->count,0,blocked,1);
    setKey(prop->keys,&prop->count,b->first,away,1);
    setKey(prop->keys,&prop->count,b->last+1,blocked,0);
    if(!haulClear(p,0,b,r))return FALSE;
    setKey(prop->keys,&prop->count,b->last,blocked,0);
    return !haulClear(p,0,b,r);
}
int haulRouteTests(void){
    Project *p=allocate(sizeof *p);
    BOOL ok=passage(p,0)&&passage(p,37)&&passage(p,-90)&&doorway(p)&&quayTests(p)&&recorded(p);
    release(p);
    return ok;
}
