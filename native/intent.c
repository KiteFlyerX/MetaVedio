#include "walk.h"
#include "drama.h"
#include "tumble.h"

// All path and support probes are in the actor's fixed starting frame.
typedef struct {
    Vec center;
    float x,y,cs,sn,top;
    int wet;
} Patch;
typedef struct {
    Patch floor[OBJECTS+1]; // The single harbour has both a terrace and a kerb.
    int count;
    float base,width;
    Vec node[VIA_POINTS+2];
    float at[VIA_POINTS+2],length;
    int points,budget;
    BOOL through;
} Course;
static float distance(Vec a,Vec b){
    Vec v=sub(a,b);return root(v.x*v.x+v.y*v.y);
}
static float absolute(float x){return x<0?-x:x;}
static int nearest(float x){return (int)(x+(x<0?-.5f:.5f));}
static Vec local(const Beat *b,Vec v){return turn(sub(v,b->from.position),-b->from.angle);}
static BOOL inside(const Patch *p,Vec v,float radius){
    Vec a=sub(v,p->center);
    return absolute(a.x*p->cs+a.y*p->sn)<=p->x+radius&&absolute(a.y*p->cs-a.x*p->sn)<=p->y+radius;
}
static BOOL riser(const Object *o){
    return o->type==BOX&&!o->count&&!o->walk&&o->size.z<=.17f;
}
static void survey(Course *c,const Project *p,const Beat *b,float w){
    memset(c,0,sizeof *c);
    c->width=w;
    for(int j=0;j<p->count;j++){
        const Object *o=p->obj+j;
        Vec pos=local(b,o->base.position);
        float angle=o->base.angle-b->from.angle,a=angle*DEG;
        if(o->type==STREET){
            c->base=pos.z;
            // Match the paved terrace and raised kerb in harbor.c. Ignore
            // the joints between stones, which are narrower than a sole.
            Vec v=o->size;
            Vec pavement=add(pos,turn(vec(-3.07f*v.x,13*v.y,0),angle));
            Vec kerb=add(pos,turn(vec(-1.98f*v.x,14.6f*v.y,0),angle));
            c->floor[c->count++]=(Patch){pavement,v.x,32*v.y,cosine(a),sine(a),pos.z+.093f*v.z,0};
            c->floor[c->count++]=(Patch){kerb,.09f*v.x,31.2f*v.y,cosine(a),sine(a),pos.z+.1125f*v.z,0};
            continue;
        }
        if(!riser(o)&&(o->type!=GROUND||o->count))continue;
        Patch tile={pos,o->size.x*.5f,o->size.y*.5f,cosine(a),sine(a),
            pos.z+(o->type==BOX?o->size.z:0),o->type==GROUND&&o->appearance};
        if(inside(&tile,vec(0,0,0),0)&&absolute(tile.top)<.002f&&pos.z<c->base)c->base=pos.z;
        c->floor[c->count++]=tile;
    }
}
static float surface(const Course *c,Vec v,int *wet){
    float top=c->base;
    int damp=0;
    for(int j=0;j<c->count;j++){
        const Patch *q=c->floor+j;
        if(q->top<top-.001f||!inside(q,v,0))continue;
        if(q->top>top+.001f)damp=0;
        if(q->top>top)top=q->top;
        damp|=q->wet;
    }
    if(wet)*wet|=damp;
    return top;
}
// Sample both sides at the heel, midsole and toe. A contact goal may
// neither straddle an edge nor stand on a tiny isolated point.
static BOOL plant(const Course *c,Vec *point,float angle,int *wet){
    float top=surface(c,*point,wet);
    if(absolute(top)>.52f)return FALSE;
    for(int j=0;j<6;j++){
        Vec pad=vec(j%2?.061f:-.061f,-.081f+.147f*(j/2),0);
        Vec probe=add(*point,turn(mul(pad,c->width),angle));
        if(absolute(surface(c,probe,wet)-top)>.001f)return FALSE;
    }
    point->z=top;
    return TRUE;
}
static Vec station(const Course *c,float at){
    at=clamp(at,0,c->length);
    int end=1;
    while(end+1<c->points&&at>c->at[end])end++;
    float span=c->at[end]-c->at[end-1];
    return mixV(c->node[end-1],c->node[end],(at-c->at[end-1])/clamp(span,.0001f,17));
}
static float facing(const Course *c,float at){
    return 2.f*nearest(stageHeading(station(c,at-.23f),station(c,at+.23f),0)*.5f);
}
static Vec footAt(const WalkPlan *p,int k){
    int i=p->count-1;
    if(i>=0&&(p->lead^(i&1))!=k)i--;
    return i<0?walkFoot(k,walkWidth(p)):landingPoint(p->goal[i]);
}
static BOOL recordWidth(const Course *c,WalkPlan *p,Vec center,float yaw,BOOL rest,float width){
    int i=p->count,k=p->lead^(i&1),wet=0;
    float side=k?1.f:-1.f,h=walkHeight(p);
    Vec delta=rest?walkFoot(k,c->width):vec(side*width*c->width,0,0);
    Vec at=add(center,turn(delta,yaw)),from=footAt(p,k),other=footAt(p,!k);
    if(i>=WALK_STEPS||distance(from,at)>1.22f*h||distance(other,at)>.72f*h+.085f)return FALSE;
    if(!plant(c,&at,yaw,&wet)||absolute(at.z-other.z)>.171f||absolute(at.z-from.z)>.251f)return FALSE;
    // Reject a crossing of the stance foot even at a tight corner.
    float high=at.z>from.z?at.z:from.z,peak=high;
    for(int j=1;j<15;j++){
        Vec v=mixV(from,at,j/15.f);
        if(distance(v,other)<.115f*c->width)return FALSE;
        float z=surface(c,v,NULL);
        if(z>peak)peak=z;
    }
    if(peak-high>.168f)return FALSE;
    int flags=nearest(500*(peak-high))|(wet?WET_SHOE:0);
    p->goal[i]=(Landing){(short)nearest(at.x*1000),(short)nearest(at.y*1000),(short)nearest(at.z*1000),
        (signed char)nearest(walkAngle(yaw)*.5f),(U8)flags};
    p->count++;
    return TRUE;
}
static BOOL record(const Course *c,WalkPlan *p,Vec center,float yaw,BOOL rest){
    if(recordWidth(c,p,center,yaw,rest,.076f))return TRUE;
    if(!c->through||rest||!p->count)return FALSE;
    // Give the outside shoe room to pass the planted shoe on a bend.
    // Each wider placement repeats reach, terrain and swing clearance tests.
    for(int j=1;j<=5;j++)
        if(recordWidth(c,p,center,yaw,rest,.076f+.036f*j))return TRUE;
    return FALSE;
}
// Bounded backtracking shortens an earlier stride when the next heel
// would land on the lip of a step. No step times or joint keys are stored.
static BOOL advance(Course *c,WalkPlan *p,float at,float heading){
    int count=p->count;
    if(count+2>WALK_STEPS||--c->budget<0)return FALSE;
    float left=c->length-at,h=walkHeight(p);
    int damp=0;
    for(int j=0;j<4;j++)surface(c,station(c,at+.18f*j),&damp);
    if((count&&p->goal[count-1].surface&WET_SHOE)||(!count&&p->initialWet))damp=1;
    float length=(damp?.278f:.51f)*h;
    if(left<length+.08f){
        float yaw=facing(c,c->length);
        Vec end=station(c,c->length);
        if(record(c,p,end,yaw,TRUE)&&record(c,p,end,yaw,TRUE)&&
            p->goal[p->count-2].z==p->goal[p->count-1].z)return TRUE;
        p->count=(U8)count;
    }
    static const float adjust[]={0,-.045f,.048f,-.09f,-.15f,-.21f,-.28f,-.34f};
    if(left<length+.18f)length=.5f*left;
    for(int j=0;j<COUNT(adjust)&&c->budget>0;j++){
        float stride=length+adjust[j]*h,along=at+stride;
        if(stride<.12f||along>c->length-.105f)continue;
        float yaw=facing(c,along);
        float bend=walkAngle(yaw-heading);
        if(absolute(bend)>49)yaw=walkAngle(heading+(bend>0?48:-48));
        if(record(c,p,station(c,along),yaw,FALSE)&&advance(c,p,along,yaw))return TRUE;
        p->count=(U8)count;
    }
    return FALSE;
}
static Vec supportMark(const WalkPlan *p){
    Landing last=p->goal[p->count-1];
    int side=p->lead^((p->count-1)&1);
    Vec offset=vec((side?.076f:-.076f)*walkWidth(p),0,0);
    return sub(landingPoint(last),turn(offset,2.f*last.heading));
}
static BOOL footprints(Course *c,const Beat *b,const Route *path,WalkPlan *p,int lead,int keep,BOOL through){
    p->count=(U8)keep;p->lead=(U8)lead;c->through=through;
    c->node[0]=keep?supportMark(p):vec(0,0,0);
    c->points=path->count+2;c->budget=640;
    for(int k=1;k<c->points;k++){
        c->node[k]=local(b,k<=path->count?path->via[k-1]:b->to.position);
        c->at[k]=c->at[k-1]+distance(c->node[k],c->node[k-1]);
    }
    c->length=c->at[c->points-1];
    if(c->length<.21f||c->length>16.01f)return FALSE;
    p->initialWet=0;
    for(int k=0;k<2;k++){
        Vec foot=walkFoot(k,c->width);
        int wet=0;
        if(!plant(c,&foot,0,&wet)||absolute(foot.z)>.002f)return FALSE;
        if(wet)p->initialWet|=(U8)(1<<k);
    }
    float heading=facing(c,0),yaw=keep?2.f*p->goal[keep-1].heading:0;
    if(keep&&absolute(walkAngle(heading-yaw))>(through?42:14)&&
       !record(c,p,c->node[0],yaw,TRUE))return FALSE;
    while(absolute(walkAngle(heading-yaw))>(keep?78:42)){
        yaw=walkAngle(yaw+(walkAngle(heading-yaw)>0?42.f:-42.f));
        if(!record(c,p,c->node[0],yaw,TRUE)||!record(c,p,c->node[0],yaw,TRUE))return FALSE;
    }
    if(!advance(c,p,0,yaw))return FALSE;
    for(int i=p->count;i<WALK_STEPS;i++)p->goal[i]=(Landing){0};
    return TRUE;
}
static BOOL matchFloor(const Course *c,const WalkPlan *plan){
    for(int j=-2;j<plan->count;j++){
        int k=j+2,wet=0;
        Vec foot=j<0?walkFoot(k,c->width):landingPoint(plan->goal[j]);
        float height=foot.z;
        float yaw=j<0?0:2.f*plan->goal[j].heading;
        BOOL material=j<0?(plan->initialWet>>k)&1:!!(plan->goal[j].surface&WET_SHOE);
        if(!plant(c,&foot,yaw,&wet)||wet!=material||absolute(height-foot.z)>.001f)return FALSE;
    }
    return TRUE;
}
typedef struct {int tick,index;} Blockage;
static BOOL obstructed(Blockage *hit,int tick,int index){
    if(hit)*hit=(Blockage){tick,index};
    return FALSE;
}
static BOOL freeCorridor(const Project *p,const Beat *b,const WalkPlan *plan,const Course *c,Blockage *hit){
    if(hit)*hit=(Blockage){-1,-1};
    if(!matchFloor(c,plan)||(!plan->interrupted&&!settledWalk(plan)))return FALSE;
    int count=walkTicks(plan);
    if(plan->interrupted)count=((b->last+1-b->first)*BALANCE_HZ+p->fps/2)/p->fps;
    const WalkFrame *a=walkSamples(plan);
    float w=walkWidth(plan);
    for(int t=0;t<=count;t++){
        const WalkFrame *f=a+t;
        if(plan->pushes[0].level){
            if(distance(f->body.foot[0],f->body.foot[1])<.108f*w)return FALSE;
            if(t&&f->body.steps!=f[-1].body.steps){
                int j=f->body.steps-1,k=plan->lead^(j&1),wet=0;
                Vec actual=f->body.foot[k];
                if(!plant(c,&actual,f->yaw[k],&wet)||absolute(actual.z-f->body.foot[k].z)>.001f||
                    wet!=!!(plan->goal[j].surface&WET_SHOE))return FALSE;
            }
        }
        for(int k=0;k<2;k++){
            float pitch=f->body.pitch[k],h=walkHeight(plan);
            Vec foot=add(f->body.foot[k],rollOffset(pitch,f->yaw[k],w,h));
            // Sweep the heel, toe and instep over the actual terrain.
            for(int j=0;j<6;j++){
                float y=(-.067f+.133f*(j/2))*w;
                Vec v=add(foot,turn(vec((j%2?.051f:-.051f)*w,y*cosine(pitch),y*sine(pitch)*h),f->yaw[k]));
                if(v.z+.005f<surface(c,v,NULL))return FALSE;
            }
        }
    }
    for(int i=0;i<p->count;i++){
        const Object *o=p->obj+i;
        if(o->id==b->actor||riser(o))continue;
        if(o->type==STREET||o->type==GROUND){
            if(o->count)return FALSE; // no moving support surfaces
            if(o->type==STREET&&!walkHarbour(o,b,plan))return FALSE;
            continue;
        }
        float radius=o->type==ACTOR?.34f:o->type==CHAIR?.22f:.5f;
        Pose obstacle=stagePose(p,o,b->first,NULL);
        Pose from=obstacle,to=obstacle;
        int last=-1;
        for(int t=0;t<=count;t++){
            if(o->count&&(o->type!=ACTOR||o->walk)){
                int frame=b->first+t*p->fps/BALANCE_HZ;
                if(frame!=last){
                    from=stagePose(p,o,frame,NULL);
                    to=stagePose(p,o,frame+1,NULL);
                    for(int key=0;key+1<o->count;key++)
                        if(o->keys[key].hold&&o->keys[key+1].frame==frame+1)to=from;
                    last=frame;
                }
                float part=(float)(t*p->fps%BALANCE_HZ)/BALANCE_HZ;
                obstacle.position=mixV(from.position,to.position,part);
                obstacle.angle=from.angle+walkAngle(to.angle-from.angle)*part;
            }
            Vec pos=local(b,obstacle.position);
            Vec center=a[t].root.position;
            float top=pos.z+o->size.z*(o->type==ACTOR?1.8f:1);
            if(pos.z>center.z+1.85f*walkHeight(plan)||top<center.z-.18f)continue;
            Vec d=turn(sub(center,pos),b->from.angle-obstacle.angle);
            float clearance=.32f*w+.025f;
            float x=o->size.x*radius,y=o->size.y*radius;
            if(top>center.z+.01f&&absolute(d.x)<x+clearance&&absolute(d.y)<y+clearance)return obstructed(hit,t,i);
            if(absolute(d.x)>x+1.45f||absolute(d.y)>y+1.45f)continue;
            // A swinging shoe can go farther sideways than the torso,
            // particularly on turns. Test both toe and heel independently.
            for(int k=0;k<2;k++){
                Vec foot=a[t].body.foot[k];
                if(foot.z+.13f<pos.z||foot.z>top)continue;
                for(int j=0;j<3;j++){
                    Vec v=add(foot,turn(vec(0,(-.02f+j*.09f)*w,0),a[t].yaw[k]));
                    Vec q=turn(sub(v,pos),b->from.angle-obstacle.angle);
                    if(absolute(q.x)<x+.066f*w&&absolute(q.y)<y+.066f*w)return obstructed(hit,t,i);
                }
            }
        }
    }
    return TRUE;
}
BOOL walkRecord(const Project *p,int j,int index){
    const Beat *b=p->drama.beats+j;
    const Route *r=p->routes+j;
    const WalkPlan *a=&r->walk;
    const Shape *shape=&p->profiles[index].shape;
    const Object *actor=p->obj+index;
    int ticks=walkTicks(a);
    if(!ticks||a->fps!=p->fps||r->count||r->cushion||b->from.pose||b->to.pose||
       (!a->interrupted&&b->last-b->first!=(ticks*p->fps+BALANCE_HZ-1)/BALANCE_HZ)||b->last>=p->frames||
       actor->size.x!=1||actor->size.y!=1||actor->size.z!=1||actor->appearance!=a->appearance||
       shape->height!=a->height||shape->build!=a->build)return FALSE;
    for(int k=0;k<a->count;k++){
        Landing point=a->goal[k];
        if(absolute(point.x)>16500||absolute(point.y)>16500||absolute(point.z)>520||
            point.heading< -90||point.heading>90)return FALSE;
    }
    if(a->interrupted){
        int span=b->last+1-b->first;
        if(j+1>=p->drama.count||span!=lossFrame(a)||b->target)return FALSE;
        const Beat *next=b+1;
        const DropCue *cue=&r[1].drop;
        int n=0;
        while(n+1<COUNT(a->pushes)&&a->pushes[n+1].level)n++;
        WalkPush v=a->pushes[n];
        if(next->action!=TUMBLE||next->actor!=b->actor||next->first!=b->last+1||
           cue->direction!=v.direction||cue->level!=1+(v.level-1)%3||
           cue->physique.kg!=a->physique.kg||cue->physique.strength!=a->physique.strength||
           cue->physique.cadence!=a->physique.cadence||cue->physique.endurance!=a->physique.endurance)return FALSE;
        for(int k=0;k<2;k++){
            const WalkFrame *f=walkAt(a,span-1+k);
            Pose expected=k?next->from:b->to;
            if(!f||distance(local(b,expected.position),f->root.position)>.0001f||
               absolute(walkAngle(expected.angle-b->from.angle-f->root.angle))>.001f||
               f->friction<.70f||absolute(f->root.position.z)>.001f)return FALSE;
        }
        return TRUE;
    }
    Vec goal=local(b,b->to.position);
    for(int jEnd=a->count-2;jEnd<a->count;jEnd++){
        Landing last=a->goal[jEnd];
        Vec v=add(goal,turn(walkFoot(a->lead^(jEnd&1),walkWidth(a)),2.f*last.heading));
        Vec delta=sub(v,landingPoint(last));
        if(dot(delta,delta)>.000002f||absolute(walkAngle(b->to.angle-b->from.angle-2.f*last.heading))>.01f)return FALSE;
    }
    return TRUE;
}
BOOL walkClear(const Project *p,int j){
    const Beat *b=p->drama.beats+j;
    const WalkPlan *plan=&p->routes[j].walk;
    Course *course=allocate(sizeof *course);
    survey(course,p,b,walkWidth(plan));
    BOOL ok=freeCorridor(p,b,plan,course,NULL);
    release(course);
    return ok;
}
static BOOL duration(Beat *b,const WalkPlan *plan){
    int ticks=walkTicks(plan);
    if(!ticks)return FALSE;
    b->last=b->first+(ticks*plan->fps+BALANCE_HZ-1)/BALANCE_HZ;
    return b->last<60*plan->fps;
}
// Search in time as well as in space. Brake onto two planted shoes at
// the last safe transfer, then retest both the wait and the full exit.
// Longer waits occupy no extra frames in the saved contact plan.
static BOOL crossing(const Project *p,Beat *b,WalkPlan *plan,Course *course,int keep){
    Blockage hit;
    if(!duration(b,plan))return FALSE;
    if(freeCorridor(p,b,plan,course,&hit))return TRUE;
    U8 saved[WALK_STEPS];memcpy(saved,plan->pause,sizeof saved);
    const int delay[]={4,7,10,13,15};
    // Resolve additional crossings only if the previous obstruction has
    // cleared and the next one is later. Bound work even in dense crowds.
    for(int pass=0;pass<4&&hit.index>=0&&p->obj[hit.index].count>=2;pass++){
        int k=plan->count-1;
        while(k>keep&&walkStepStart(plan,k)>hit.tick-BALANCE_HZ/2)k--;
        if(k<keep||walkStepStart(plan,k)>=hit.tick)break;
        int earliest=maxI(keep,k-1);
        BOOL advanced=FALSE;
        for(;k>=earliest&&!advanced;k--){
            if(plan->pause[k])continue;
            int begin=walkStepStart(plan,k);
            for(int i=0;i<COUNT(delay);i++){
                plan->pause[k]=(U8)delay[i];
                if(!duration(b,plan))break;
                Blockage next;
                if(freeCorridor(p,b,plan,course,&next))return TRUE;
                if(next.tick>=0&&next.tick<begin+delay[i]*(BALANCE_HZ/4))break;
                if(next.index!=hit.index&&next.tick>hit.tick+delay[i]*(BALANCE_HZ/4)){
                    hit=next;advanced=TRUE;keep=k+1;break;
                }
            }
            if(!advanced)plan->pause[k]=0;
        }
        if(!advanced)break;
    }
    memcpy(plan->pause,saved,sizeof saved);return FALSE;
}
static BOOL choose(const Project *p,int i,Beat *b,WalkPlan *plan,int keep,int frame,BOOL through){
    const Shape *shape=&p->profiles[i].shape;
    plan->appearance=(U8)p->obj[i].appearance;
    plan->height=(U8)shape->height;plan->build=(U8)shape->build;plan->fps=(U8)p->fps;
    Course *course=allocate(sizeof *course);
    survey(course,p,b,walkWidth(plan));
    Beat tail=*b;
    if(keep){
        plan->count=(U8)keep;
        Vec mark=supportMark(plan);
        tail.from.position=add(b->from.position,turn(mark,b->from.angle));
        tail.first=frame;
    }
    BOOL ok=FALSE;
    int first=keep?plan->lead:0;
    for(int detour=0;detour<2&&!ok;detour++){
        Route path;
        if(!walkPath(p,i,&tail,&path,detour))continue;
        for(int lead=first;lead<=(keep?first:1)&&!ok;lead++){
            if(!footprints(course,b,&path,plan,lead,keep,through))continue;
            Landing last=plan->goal[plan->count-1];
            b->to.angle=walkAngle(b->from.angle+2.f*last.heading);
            b->to.position.z=b->from.position.z+.001f*last.z;
            ok=crossing(p,b,plan,course,keep);
        }
    }
    release(course);return ok;
}
static BOOL destinationOf(const Project *p,int index,Beat *b,Vec destination,int target){
    Pose start=b->from;
    float length=distance(start.position,destination),gap=0;
    if(target){
        int i=findObject(p,target);
        if(i==index||(target>0&&i<0))return FALSE;
        if(i>=0){
            const Object *other=p->obj+i;
            if(other->type==ACTOR)gap=1.14f;
            else if(other->type==CHAIR)gap=.78f;
            else if(other->type!=GROUND&&!riser(other))gap=.58f+.5f*distance(other->size,vec(0,0,0));
        }else if(target<=SEAT_BASE)gap=.78f;
    }
    if(!(length>gap+.20f&&length<gap+16.01f))return FALSE;
    b->to.position=mixV(start.position,destination,1-gap/length);
    b->to.position.z=start.position.z;
    b->target=target;
    return TRUE;
}
static BOOL inheritFatigue(const Project *p,int n,int actor,int first,WalkPlan *plan){
    // Carry remaining recruitment loss across dialogue and other actors'
    // turns. The snapshot makes ordinary seeking and retargeting local.
    for(int j=n-1;j>=0;j--){
        const Beat *prior=p->drama.beats+j;
        if(prior->actor!=actor||prior->action!=WALK_TO)continue;
        float seconds=(first-prior->last)/(float)p->fps;
        float recovery=.18f*relativeLevel(plan->physique.endurance);
        float left=1/(1+recovery*seconds/32);
        for(int m=0;m<5;m++)left*=left;
        const WalkFrame *end=walkAt(&p->routes[j].walk,prior->last-prior->first);
        if(!end)return FALSE;
        for(int k=0;k<2;k++)plan->initialLoss[k]=(unsigned short)nearest(10000*end->fatigue[k]*left);
        break;
    }
    return TRUE;
}
static BOOL install(Project *p,int n,const Beat *b,const WalkPlan *plan){
    Project *trial=allocate(sizeof *trial);*trial=*p;
    trial->drama.beats[n]=*b;
    if(n==p->drama.count){
        trial->drama.count++;
        trial->reactions[n]=(Reaction){0};
    }
    trial->routes[n]=(Route){0};trial->routes[n].walk=*plan;
    if(b->last>=p->frames){
        if(p->cut==p->frames)trial->cut=b->last+1;
        if(p->night==p->frames)trial->night=b->last+1;
        if(p->fog==p->frames)trial->fog=b->last+1;
        trial->frames=b->last+1;
    }
    // A pulse does not change the authored duration or the endpoint.
    // Reintegrate the same actor's later walks with updated starting
    // fatigue, then validate the entire timeline before publishing.
    BOOL ok=TRUE;
    for(int j=n+1;j<trial->drama.count&&ok;j++){
        const Beat *later=trial->drama.beats+j;
        if(later->actor==b->actor&&later->action==WALK_TO)
            ok=inheritFatigue(trial,j,b->actor,later->first,&trial->routes[j].walk);
    }
    ok=ok&&validProject(trial);
    if(ok)*p=*trial;
    release(trial);return ok;
}
static BOOL insertPush(Project *p,int index,int frame,int direction,int level,BOOL allowFall,BOOL rise){
    const Beat *b=speakingAt(p,frame);
    if(!b||(U32)index>=(U32)p->count||(U32)direction>3||level<1||level>(allowFall?6:3))return FALSE;
    int j=(int)(b-p->drama.beats);
    if(b->actor!=p->obj[index].id||b->action!=WALK_TO||frame<b->first||frame>=b->last||
       !walkRecord(p,j,index))return FALSE;
    WalkPlan plan=p->routes[j].walk;
    if(plan.interrupted)return FALSE;
    int tick=((frame-b->first)*BALANCE_HZ+p->fps/2)/p->fps;
    int n=0;
    while(n<COUNT(plan.pushes)&&plan.pushes[n].level)n++;
    if(n==COUNT(plan.pushes))return FALSE;
    int at=n;
    while(at>0&&plan.pushes[at-1].tick>tick){
        plan.pushes[at]=plan.pushes[at-1];at--;
    }
    plan.pushes[at]=(WalkPush){(unsigned short)tick,(U8)direction,(U8)level};
    if(!walkTicks(&plan))return FALSE;
    U32 bytes=(tick+1)*sizeof(WalkFrame);
    U32 previous=digest(walkSamples(&p->routes[j].walk),bytes);
    if(digest(walkSamples(&plan),bytes)!=previous)return FALSE;
    if(allowFall&&j+1==p->drama.count&&at==n&&j+1<BEATS){
        int span=lossFrame(&plan);
        if(span>1){
            // A failed recovery changes the end mark. Never discard later
            // authored beats or accept a collision as a reason to fall.
            Project *trial=allocate(sizeof *trial);*trial=*p;
            Beat *walk=trial->drama.beats+j;
            Pose end=walkMark(b,&plan,b->first+span-1);
            Pose start=walkMark(b,&plan,b->first+span);
            walk->last=b->first+span-1;walk->to=end;walk->target=0;
            plan.interrupted=1;
            trial->routes[j].walk=plan;
            int first=walk->last+1;
            trial->drama.beats[j+1]=(Beat){b->actor,0,TUMBLE,first,first,start,start};
            trial->routes[j+1]=(Route){.drop={direction,1+(level-1)%3,0,plan.physique,1}};
            trial->reactions[j+1]=(Reaction){0};
            trial->drama.count++;
            BOOL ok=finishMovingDrop(trial,index,j+1,rise)&&validProject(trial);
            if(ok)*p=*trial;
            release(trial);return ok;
        }
    }
    return install(p,j,b,&plan);
}
BOOL disturbWalk(Project *p,int index,int frame,int direction,int level){
    return insertPush(p,index,frame,direction,level,FALSE,FALSE);
}
BOOL pushWalkingActor(Project *p,int index,int frame,int direction,int level,BOOL rise){
    return insertPush(p,index,frame,direction,level,TRUE,rise);
}
// The editor sends a floor point. A model sends a visible target, with a
// stopping distance for its silhouette. Neither supplies stride or timing.
BOOL planWalk(Project *p,int index,int first,Vec destination,int target){
    int n=p->drama.count;
    if((U32)index>=(U32)p->count||n>=BEATS||first<0||first>=p->fps*60||
       (n&&p->drama.beats[n-1].last>=first))return FALSE;
    const Object *o=p->obj+index;
    const Beat *drop=lastDrop(p,o->id,first);
    if(o->type!=ACTOR||seatAt(p,o->id,first)||(drop&&!p->routes[drop-p->drama.beats].drop.rise))return FALSE;
    Pose start=stagePose(p,o,first,NULL);
    start.pose=0;
    Beat b={o->id,target,WALK_TO,first,first,start,start};
    WalkPlan plan={.physique=p->profiles[index].physique};
    if(!inheritFatigue(p,n,o->id,first,&plan))return FALSE;
    return destinationOf(p,index,&b,destination,target)&&choose(p,index,&b,&plan,0,first,FALSE)&&install(p,n,&b,&plan);
}
// Retarget only the unfinished last walk. A new command may replace
// uncommitted contacts, never the pose already seen by the director.
static BOOL revise(Project *p,int index,int frame,const Vec *point,int target,BOOL through){
    int n=p->drama.count-1;
    if(n<0||(U32)index>=(U32)p->count)return FALSE;
    Beat b=p->drama.beats[n];
    if(b.action!=WALK_TO||b.actor!=p->obj[index].id||frame>=b.last||
       (p->fps!=24&&p->fps!=25&&p->fps!=30)||!walkRecord(p,n,index))return FALSE;
    int seen=frame-b.first;
    WalkPlan plan=p->routes[n].walk;
    int keep=committedSteps(&plan,seen);
    // Convert the first terminal landing into a passing contact. Dropping
    // only its closing partner preserves the stance phase across the join.
    if(through&&keep<plan.count)keep=plan.count-1;
    if(keep+2>WALK_STEPS||keep==plan.count)return FALSE;
    int ticks=seen<0?0:(seen*BALANCE_HZ+p->fps/2)/p->fps+1;
    if(ticks>walkTicks(&plan))return FALSE;
    U32 bytes=(U32)ticks*sizeof(WalkFrame);
    U32 history=bytes?digest(walkSamples(&plan),bytes):0;
    BOOL ok=FALSE;
    if(point){
        if(!destinationOf(p,index,&b,*point,target))return FALSE;
    }else{
        Course *course=allocate(sizeof *course);
        survey(course,p,&b,walkWidth(&plan));
        ok=crossing(p,&b,&plan,course,keep);
        release(course);
    }
    if(!ok){
        memset(plan.pause+keep,0,WALK_STEPS-keep);
        if(!choose(p,index,&b,&plan,keep,maxI(frame,b.first),through)){
            // A through step still has to pass all the reach, clearance
            // and balance tests. Restore double support on a tight turn.
            if(!through||!choose(p,index,&b,&plan,keep,maxI(frame,b.first),FALSE))return FALSE;
        }
    }
    if(ticks>walkTicks(&plan)||(bytes&&digest(walkSamples(&plan),bytes)!=history))return FALSE;
    return install(p,n,&b,&plan);
}
BOOL redirectWalk(Project *p,int index,int frame,Vec point,int target){
    return revise(p,index,frame,&point,target,FALSE);
}
BOOL extendWalk(Project *p,int index,int frame,Vec point,int target){
    return revise(p,index,frame,&point,target,TRUE);
}
BOOL adaptWalk(Project *p,int frame){
    int n=p->drama.count-1;
    return n>=0&&revise(p,findObject(p,p->drama.beats[n].actor),frame,NULL,0,FALSE);
}
