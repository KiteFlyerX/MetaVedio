#include "drama.h"
#include "walk.h"
#include "cargo.h"
#include "team.h"

// Local 8-connected A* search. It runs during a decision, never during playback.
enum { SIDE=45, CELLS=SIDE*SIDE, CENTER=CELLS/2 };
static const float pitch=.16f;
typedef struct { Vec p; float cs,sn,x,y; } Obstacle;
typedef struct { float g,h; int parent,state; } Node;
typedef struct {
    Obstacle obstacle[OBJECTS+40];
    int count;
    Vec origin,goal;
    const Object *street;
    Pose quay;
    Node nodes[CELLS];
    int trace[CELLS];
} Search;
static float dist(Vec a,Vec b){
    Vec d=sub(a,b);return root(d.x*d.x+d.y*d.y);
}
static Vec relative(Vec p,Vec center,float cs,float sn){
    Vec d=sub(p,center);
    return vec(d.x*cs+d.y*sn,d.y*cs-d.x*sn,0);
}
static Vec quayLocal(const Search *map,Vec p){
    Vec q=turn(sub(p,map->quay.position),-map->quay.angle);
    return vec(q.x/map->street->size.x,q.y/map->street->size.y,0);
}
static void obstacle(Search *map,Vec p,float angle,float x,float y,float radius){
    if(dist(map->origin,p)>18+x+y+radius)return;
    map->obstacle[map->count++]=(Obstacle){p,cosine(angle*DEG),sine(angle*DEG),x+radius,y+radius};
}
static void district(Search *map,Vec point,float radius,float clearance){
    Vec scale=map->street->size;
    Vec v=vec(point.x*scale.x,point.y*scale.y,0);
    Vec center=add(map->quay.position,turn(v,map->quay.angle));
    obstacle(map,center,map->quay.angle,radius*scale.x,radius*scale.y,clearance);
}
static void harbour(Search *map,const Object *street,Pose pose,int seat,float width){
    map->street=street;map->quay=pose;
    for(int j=0;j<CAFE_TABLES;j++)district(map,vec(-2.68f,cafeY(j),0),.435f,width);
    for(int j=0;j<CAFE_TABLES*2;j++)if(SEAT_BASE-j!=seat)district(map,cafeChair(j),.22f,width);
    for(int j=0;j<4;j++)district(map,vec(-2.19f,1.32f+8.8f*j,0),.185f,width);
    for(int j=0;j<6;j++)district(map,vec(2.8f,-2.26f+8.05f*j,0),.185f,width);
}
static void prepare(Search *map,const Project *p,const Observation *s,int seat,int terrain){
    map->origin=s->self.position;
    float width=clamp(.29f*p->obj[s->index].size.x,.18f,2);
    if(terrain)width=.48f;
    for(int i=0;i<p->count;i++){
        if(i==s->index)continue;
        const Object *o=&p->obj[i];
        Pose a=stagePose(p,o,s->frame,NULL);
        Vec v=o->size;
        if(o->type==STREET){
            harbour(map,o,a,seat,width);
        }else if(o->type!=GROUND&&o->id!=seat){
            float z=a.position.z-map->origin.z;
            if(terrain==1&&o->type==BOX&&!o->count&&!o->walk&&v.z<=.17f&&z+v.z<=.51f)continue;
            if(z>1.8f*p->obj[s->index].size.z||z+(o->type==ACTOR?1.8f:1)*v.z<.04f)continue;
            float extent=o->type==ACTOR?.34f:o->type==CHAIR?.22f:.5f;
            obstacle(map,a.position,a.angle,extent*v.x,extent*v.y,width);
        }
    }
}
static BOOL clip(float start,float end,float radius,float *lo,float *hi){
    float d=end-start;
    if(d<.00001f&&d>-.00001f)return start>=-radius&&start<=radius;
    float a=(-radius-start)/d,b=(radius-start)/d;
    if(a>b){float t=a;a=b;b=t;}
    if(a>*lo)*lo=a;
    if(b<*hi)*hi=b;
    return *lo<=*hi;
}
static BOOL clear(const Search *map,Vec a,Vec b){
    if(map->street){
        Vec q=quayLocal(map,b);
        if(q.x< -3.8f||q.x>2.26f||q.y< -15||q.y>40)return FALSE;
    }
    for(int j=0;j<map->count;j++){
        const Obstacle *o=&map->obstacle[j];
        Vec u=relative(a,o->p,o->cs,o->sn),v=relative(b,o->p,o->cs,o->sn);
        float lo=0,hi=1;
        if(clip(u.x,v.x,o->x,&lo,&hi)&&clip(u.y,v.y,o->y,&lo,&hi)){
            // Allow a pre-existing overlap to separate, never deepen it.
            if(lo==0&&dot(u,sub(v,u))>0)continue;
            return FALSE;
        }
    }
    return TRUE;
}
static Vec point(const Search *map,int i){
    return add(map->origin,vec(pitch*(i%SIDE-SIDE/2),pitch*(i/SIDE-SIDE/2),0));
}
static int findPath(Search *map){
    Node *nodes=map->nodes;
    int best=CENTER;
    nodes[best]=(Node){0,dist(map->origin,map->goal),-1,1};
    for(int pass=0;pass<CELLS;pass++){
        int cur=-1;
        float min=1e9f;
        for(int i=0;i<CELLS;i++)if(nodes[i].state==1){
            float score=nodes[i].g+nodes[i].h;
            if(score<min){min=score;cur=i;}
        }
        if(cur<0)break;
        nodes[cur].state=2;
        if(nodes[cur].h<nodes[best].h)best=cur;
        Vec v=point(map,cur);
        if(clear(map,v,map->goal))return cur;
        if(nodes[cur].g>4.6f)continue;
        for(int dx=-1;dx<=1;dx++)for(int dy=-1;dy<=1;dy++){
            int x=cur%SIDE+dx,y=cur/SIDE+dy;
            if((U32)x>=SIDE||(U32)y>=SIDE)continue;
            int k=y*SIDE+x;
            if(nodes[k].state==2)continue;
            float g=nodes[cur].g+pitch*(dx&&dy?1.414214f:1);
            if(nodes[k].state&&g>=nodes[k].g)continue;
            Vec q=point(map,k);
            if(clear(map,v,q))nodes[k]=(Node){g,dist(q,map->goal),cur,1};
        }
    }
    return best;
}
float stageHeading(Vec a,Vec b,float fallback){
    Vec d=sub(b,a);
    if(dist(a,b)<.001f)return fallback;
    // Monotonic angle search on one half-circle, also used by camera re-seeks.
    float lo=d.x>0?-180.f:0.f,hi=lo+180;
    for(int i=0;i<10;i++){
        float mid=(lo+hi)*.5f;
        if(dot(d,turn(vec(-1,0,0),mid))>0)lo=mid;else hi=mid;
    }
    return (float)(int)((lo+hi)*.5f+(lo<0?-.5f:.5f));
}
static Vec heightAt(const Search *map,Vec v){
    if(map->street){
        Vec q=quayLocal(map,v);
        v.z=map->quay.position.z+.093f*map->street->size.z*clamp((-1.81f-q.x)*3,0,1);
    }
    return v;
}
static BOOL traceRoute(Search *map,const Target *target,Beat *beat,Route *route,BOOL exact){
    BOOL sit=beat->action==SIT_DOWN;
    Vec start=map->origin,goal=target->position;
    if(!sit&&!exact){
        float gap=target->actor?1.18f:target->seat?.69f:.08f;
        float length=dist(start,goal);
        if(length<=gap){beat->action=FACE_ACTOR;return TRUE;}
        goal=mixV(start,goal,1-gap/length);
    }
    goal.z=start.z;map->goal=goal;
    int cur=clear(map,start,goal)?CENTER:findPath(map);
    BOOL arrived=clear(map,point(map,cur),goal);
    if((sit||exact)&&!arrived)return FALSE;
    int n=0;
    for(int i=cur;i!=CENTER;i=map->nodes[i].parent)map->trace[n++]=i;
    Vec prev=start;
    float left=exact?16.f:sit?1.86f:2.4f;
    for(;;){
        Vec next=goal;
        if(!arrived||!clear(map,prev,goal)){
            if(!n)break;
            int k=0;
            while(k<n&&!clear(map,prev,point(map,map->trace[k])))k++;
            if(k==n)return FALSE;
            next=point(map,map->trace[k]);n=k;
        }else n=0;
        float length=dist(prev,next);
        if(length>left){
            if(sit||exact)return FALSE;
            next=mixV(prev,next,left/length);length=left;
        }
        Vec end=heightAt(map,next);
        if(end.x< -500||end.x>500||end.y< -500||end.y>500||end.z< -500||end.z>500)return FALSE;
        if(length>.001f)beat->to.position=end;
        left-=length;
        if(left<=.001f||(!n&&(!arrived||dist(next,goal)<.001f)))break;
        if(route->count>=VIA_POINTS)return FALSE;
        route->via[route->count++]=end;
        prev=next;
    }
    if(exact)return dist(beat->to.position,goal)<.002f;
    if(sit){
        if(dist(beat->to.position,goal)>.002f)return FALSE;
        beat->to.position=target->position;
        beat->to.angle=target->yaw;
        route->cushion=target->cushion;
    }else if(!route->count&&dist(start,beat->to.position)<.02f)beat->action=FACE_ACTOR;
    return TRUE;
}
BOOL planRoute(const Project *p,const Observation *s,const Target *target,Beat *beat,Route *route){
    beat->to.angle=stageHeading(beat->from.position,target->position,beat->from.angle);
    if(beat->action!=APPROACH&&beat->action!=SIT_DOWN)return TRUE;
    Search *map=allocate(sizeof *map);
    prepare(map,p,s,beat->action==SIT_DOWN?target->id:0,0);
    BOOL ok=traceRoute(map,target,beat,route,FALSE);
    release(map);return ok;
}
// Walk all the way to the assigned side. A partially reachable point is
// insufficient: both performers must arrive before either closes a hand.
BOOL teamWalk(const Project *p,int i,Pose goal,int frame,Beat *b,Route *r){
    Observation *s=allocate(sizeof *s);
    s->index=i;s->frame=frame;s->self=stagePose(p,p->obj+i,frame,NULL);
    *b=(Beat){.from=s->self,.to=s->self,.action=APPROACH,.actor=p->obj[i].id,.first=frame};
    *r=(Route){0};
    Search *map=allocate(sizeof *map);
    prepare(map,p,s,0,0);
    release(s);
    Target target={.position=goal.position};
    BOOL ok=traceRoute(map,&target,b,r,TRUE);
    release(map);
    if(!ok)return FALSE;
    Vec prev=b->from.position;
    float length=0;
    for(int k=0;k<=r->count;k++){
        Vec next=k<r->count?r->via[k]:goal.position;
        length+=dist(prev,next);prev=next;
    }
    b->to=goal;
    if(length<.002f)b->action=FACE_ACTOR;
    b->last=frame+(int)((.58f+length/1.03f)*p->fps);
    return b->last<60*p->fps;
}
BOOL planStand(const Project *p,const Observation *s,Beat *b){
    Search *map=allocate(sizeof *map);
    prepare(map,p,s,s->seated,0);
    BOOL ok=FALSE;
    for(int j=0;j<3&&!ok;j++){
        Vec side=turn(vec(.74f,0,0),b->from.angle);
        if(map->street&&dot(side,turn(vec(1,0,0),map->quay.angle))<0)side=mul(side,-1);
        Vec offset=j==2?turn(vec(0,.72f,0),b->from.angle):j?mul(side,-1):side;
        Vec point=add(b->from.position,offset);
        if(clear(map,map->origin,point)){
            b->to.position=heightAt(map,point);
            b->to.angle=stageHeading(map->origin,point,b->from.angle);
            ok=TRUE;
        }
    }
    release(map);return ok;
}
static float blendAngle(float a,float b,float t){
    float delta=b-a;
    while(delta>180)delta-=360;
    while(delta< -180)delta+=360;
    return a+delta*t*t*(3-2*t);
}
// Ramp the route speed up and down without changing when a chair is
// reached. Integrate a linear velocity ramp and normalize the distance.
float walkProgress(const Beat *b,int frame){
    float t=(float)(frame-b->first)/(b->last-b->first);
    float u=b->action==SIT_DOWN?t/.60f:b->action==STAND_UP?(t-.45f)/.55f:t;
    u=clamp(u,0,1);
    const float ramp=.17f;
    if(u<ramp)return u*u/(2*ramp*(1-ramp));
    if(u>1-ramp)return 1-(1-u)*(1-u)/(2*ramp*(1-ramp));
    return (u-.5f*ramp)/(1-ramp);
}
Pose routePose(const Beat *b,const Route *r,int frame,Object *body){
    if(b->action==WALK_TO)return walkMark(b,&r->walk,frame);
    if(b->action==HAUL)return carrierAt(b,r,(float)(frame-b->first)/(b->last-b->first));
    return routeSample(b,r,walkProgress(b,frame),(float)(frame-b->first)/(b->last-b->first),body);
}
// Foot contact probes and the body use the same polyline and turn angles.
Pose routeSample(const Beat *b,const Route *r,float walk,float time,Object *body){
    Pose a=b->from;
    // Recovery already rotates and translates the individual body
    // segments. Commit the new stage mark only on the final frame.
    if(b->action==TUMBLE||b->action==STEADY_SELF||(b->action==STUMBLE&&r->brace.level))return time>=1?b->to:a;
    a.angle=blendAngle(a.angle,b->to.angle,clamp(time*(b->action==FACE_ACTOR?2.f:4.f),0,1));
    if(b->action!=APPROACH&&b->action!=SIT_DOWN&&b->action!=STAND_UP)return a;
    Vec points[VIA_POINTS+2];
    float accum[VIA_POINTS+2]={0};
    points[0]=b->from.position;
    for(int i=0;i<=r->count;i++){
        points[i+1]=i==r->count?b->to.position:r->via[i];
        accum[i+1]=accum[i]+dist(points[i],points[i+1]);
    }
    float total=accum[r->count+1],along=walk*total;
    int k=0;
    while(k<r->count&&along>=accum[k+1])k++;
    float segment=accum[k+1]-accum[k];
    a.position=mixV(points[k],points[k+1],segment>.00001f?(along-accum[k])/segment:1);
    if(total>.02f){
        float yaw=stageHeading(points[k],points[k+1],b->from.angle);
        float previous=k?stageHeading(points[k-1],points[k],yaw):b->from.angle;
        a.angle=blendAngle(previous,yaw,clamp((along-accum[k])/.23f,0,1));
        a.angle=blendAngle(a.angle,b->to.angle,clamp((walk-.76f)/.24f,0,1));
        if(body&&walk<1&&(walk>0||b->action!=STAND_UP)){
            body->walk=1;body->count=r->count+2;
            for(int j=0;j<body->count;j++){
                Pose key=b->from;key.position=points[j];
                int f=b->first+(int)((b->last-b->first)*accum[j]/total*(b->action==SIT_DOWN?.60f:1));
                body->keys[j]=(Key){f,0,key};
            }
        }
    }
    return a;
}
// Recheck the simulated path against the same embedded furniture used
// during pathfinding, including after a street is moved in the editor.
BOOL walkHarbour(const Object *street,const Beat *b,const WalkPlan *plan){
    Search *map=allocate(sizeof *map);
    map->origin=b->from.position;
    harbour(map,street,atFrame(street,b->first),0,.32f*walkWidth(plan)+.025f);
    Vec prev=map->origin;
    const WalkFrame *sample=walkSamples(plan);
    int count=walkTicks(plan);
    if(plan->interrupted)count=((b->last+1-b->first)*BALANCE_HZ+plan->fps/2)/plan->fps;
    BOOL ok=TRUE;
    for(int t=0;t<=count;t++){
        Vec v=add(map->origin,turn(sample[t].root.position,b->from.angle));
        if(!clear(map,prev,v)){ok=FALSE;break;}
        prev=v;
    }
    release(map);
    return ok;
}
// The actor can use a low surface if a whole shoe fits. If the step
// planner finds no safe landing, try the same search with a detour.
BOOL walkPath(const Project *p,int index,const Beat *b,Route *route,BOOL avoidLow){
    Observation *s=allocate(sizeof *s);
    s->index=index;s->self=b->from;s->frame=b->first;
    Search *map=allocate(sizeof *map);
    prepare(map,p,s,0,avoidLow?2:1);
    release(s);
    Target target={.position=b->to.position};
    Beat temp=*b;
    *route=(Route){0};
    BOOL ok=traceRoute(map,&target,&temp,route,TRUE);
    release(map);return ok;
}
