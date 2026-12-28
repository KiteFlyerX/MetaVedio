#include "skid.h"
#include "drama.h"
#include "cargo.h"
#include "slip.h"
#include "team.h"
#include "brace.h"
#include "tumble.h"
#include "motion.h"
#include "walk.h"

static BOOL textOK(const WCHAR *s,int cap){
    for(int i=0;i<cap;i++){
        if(!s[i])return TRUE;
        if(s[i]<32||(s[i]>=0xdc00&&s[i]<=0xdfff))return FALSE;
        if(s[i]>=0xd800&&s[i]<=0xdbff){
            if(++i>=cap||s[i]<0xdc00||s[i]>0xdfff)return FALSE;
        }
    }
    return FALSE;
}
#define TEXT_OK(field) textOK(field,COUNT(field))
static BOOL poseOK(Pose a){
    Vec v=a.position;
    return dot(v,v)<=750000&&v.x>=-500&&v.x<=500&&v.y>=-500&&v.y<=500&&v.z>=-500&&v.z<=500&&
        a.angle>=-3600&&a.angle<=3600&&a.pose>=-89&&a.pose<=89;
}
const WCHAR *actionLabel(int action){
    static const WCHAR *const labels[]={L"停留",L"转向",L"靠近",L"致意",L"入座",L"起身",
        L"拿空杯",L"拿瓶装水",L"搬重箱",L"搬运箱子",L"双人合抬",L"邀请合抬",L"失衡",L"求扶",L"请人接应",L"自由跌倒",L"受力站稳",L"走到"};
    _Static_assert(COUNT(labels)==ACTIONS,"missing action label");
    return (U32)action<ACTIONS?labels[action]:L"";
}
static const Beat *posture(const Project *p,int actor,int frame,int *chair){
    *chair=0;
    for(int j=p->drama.count-1;j>=0;j--){
        const Beat *b=&p->drama.beats[j];
        if(b->actor!=actor||b->first>frame)continue;
        if(b->action==STAND_UP&&b->last<=frame)return NULL;
        if(b->action==SIT_DOWN){*chair=b->target;return b;}
    }
    int index=findObject(p,actor);
    if(index>=0&&frame>=0)*chair=p->prior[index].seat;
    return NULL;
}
int seatAt(const Project *p,int actor,int frame){
    int seat;
    posture(p,actor,frame,&seat);return seat;
}
int seatOwner(const Project *p,int seat,int frame){
    if(!seat)return 0;
    for(int j=p->drama.count-1;j>=0;j--){
        const Beat *b=&p->drama.beats[j];
        if(b->first<=frame&&b->action==SIT_DOWN&&b->target==seat)
            return seatAt(p,b->actor,frame)==seat?b->actor:0;
    }
    for(int i=0;i<p->count;i++)if(p->prior[i].seat==seat&&seatAt(p,p->obj[i].id,frame)==seat)
        return p->obj[i].id;
    return 0;
}
float sittingAt(const Project *p,int actor,int frame,float *cushion){
    int seat;
    const Beat *sit=posture(p,actor,frame,&seat);
    if(!seat)return 0;
    if(cushion)*cushion=sit?p->routes[sit-p->drama.beats].cushion:p->prior[findObject(p,actor)].cushion;
    const Beat *now=speakingAt(p,frame);
    if(now&&now->actor==actor&&now->action==STAND_UP)
        return seatWeight(now,frame);
    return sit?seatWeight(sit,frame):1;
}
static BOOL validSeat(const Project *p,int seat){
    if(seat<=SEAT_BASE&&seat>=LAST_SEAT){
        for(int k=0;k<p->count;k++)if(p->obj[k].type==STREET)return TRUE;
        return FALSE;
    }
    int i=findObject(p,seat);
    return i>=0&&p->obj[i].type==CHAIR;
}
BOOL usedSeat(const Project *p,const Object *o){
    if(o->type!=STREET&&o->type!=CHAIR)return FALSE;
    for(int k=0;k<p->count;k++){
        int seat=p->prior[k].seat;
        if(seat==o->id||(seat<0&&o->type==STREET))return TRUE;
    }
    for(int j=0;j<p->drama.count;j++){
        const Beat *b=&p->drama.beats[j];
        if(b->action==SIT_DOWN&&(b->target==o->id||(b->target<0&&o->type==STREET)))return TRUE;
    }
    return FALSE;
}
static BOOL percent(int v,int low,int high){return v==0||(v>=low&&v<=high);}
BOOL validShape(const Shape *s){
    return percent(s->height,150,205)&&percent(s->build,80,120)&&percent(s->face,85,115)&&
        percent(s->jaw,85,115)&&percent(s->eyes,90,110)&&percent(s->nose,80,120)&&
        s->skin<=0xffffff&&s->hair<=0xffffff&&s->pants<=0xffffff;
}
int actingChannel(const Project *p,int index){return p->profiles[index].acting;}
const WCHAR *currentGoal(const Project *p,int index,int frame){
    for(int i=p->drama.count-1;i>=0;i--){
        const Beat *b=&p->drama.beats[i];
        if(b->actor==p->obj[index].id&&b->last<frame&&*p->reactions[i].goal)return p->reactions[i].goal;
    }
    return p->drama.roles[index].goal;
}
static BOOL validReaction(const Reaction *x){
    return TEXT_OK(x->goal)&&TEXT_OK(x->mood)&&(U32)x->next<1000000;
}
BOOL validDrama(const Project *p){
    const Drama *d=&p->drama;
    if((U32)d->count>BEATS||!TEXT_OK(d->direction)||!TEXT_OK(p->world))return FALSE;
    for(int i=0;i<p->count;i++){
        const Role *r=&d->roles[i];
        const Profile *a=&p->profiles[i];
        if(!validFaceSet(p,i)||(U32)a->acting>=CHANNELS||(U32)a->design>CHANNELS||(U32)a->image>=CHANNELS||
            (U32)a->locks>15||!TEXT_OK(a->publicFacts)||!TEXT_OK(a->privateFacts)||
            !TEXT_OK(a->persona)||!TEXT_OK(a->style)||!validShape(&a->shape)||!validPhysique(a->physique)||
            (a->photo&&(p->obj[i].type!=ACTOR||!getPhoto(a->photo))))return FALSE;
        if(!TEXT_OK(r->name)||!TEXT_OK(r->identity)||!TEXT_OK(r->goal)||!TEXT_OK(r->memory))return FALSE;
    }
    int prev=-1,seats[OBJECTS]={0};
    for(int i=0;i<p->count;i++){
        const Continuity *c=&p->prior[i];
        if(!TEXT_OK(c->notes))return FALSE;
        if(!c->seat)continue;
        if(p->obj[i].type!=ACTOR||!validSeat(p,c->seat)||!(c->cushion>0&&c->cushion<=24))return FALSE;
        for(int j=0;j<i;j++)if(seats[j]==c->seat)return FALSE;
        seats[i]=c->seat;
    }
    for(int j=0;j<d->count;j++){
        const Beat *b=&d->beats[j];
        int i=findObject(p,b->actor);
        if(i<0||p->obj[i].type!=ACTOR||b->first<=prev||b->first>=b->last||b->last>=MAX_FRAMES||
           (U32)b->action>=ACTIONS||b->target<LAST_SEAT||b->target>=1000000||
           !poseOK(b->from)||!poseOK(b->to)||!TEXT_OK(b->line)||!TEXT_OK(b->memory))return FALSE;
        if(!validReaction(&p->reactions[j]))return FALSE;
        const Route *route=&p->routes[j];
        if((U32)route->count>VIA_POINTS||!(route->cushion>=0&&route->cushion<=24))return FALSE;
        for(int k=0;k<route->count;k++){
            Pose point={route->via[k],0,0};
            if(!poseOK(point))return FALSE;
        }
        if(b->action==SIT_DOWN){
            if(seats[i]||!validSeat(p,b->target)||route->cushion<=0)return FALSE;
            for(int k=0;k<p->count;k++)if(seats[k]==b->target)return FALSE;
            seats[i]=b->target;
        }else if(b->action==STAND_UP){
            if(!seats[i])return FALSE;
            seats[i]=0;
        }else if(b->action==UNSTEADY){
            int other=findObject(p,b->target);
            if(other<0||other==i||p->obj[other].type!=ACTOR||p->reactions[j].next!=b->target||
               seats[i]||seats[other]||route->count||!*b->line)return FALSE;
        }else if(b->action==WALK_TO){
            if(seats[i]||!walkRecord(p,j,i))return FALSE;
        }else if(b->action==TUMBLE||b->action==STEADY_SELF){
            if(seats[i]||!validDrop(p,j,i))return FALSE;
        }else if(b->action==STUMBLE){
            int other=findObject(p,b->target);
            if(other<0||seats[i]||seats[other]||!validBrace(p,j))return FALSE;
        }else if(b->action==TEAM_LIFT){
            if(seats[i]||!validTeam(p,j)||seats[findObject(p,route->team.peer)])return FALSE;
        }else if(b->action==OFFER_LIFT||b->action==OFFER_SPOT){
            int other=findObject(p,p->reactions[j].next),box=findObject(p,b->target);
            if(seats[i]||route->count||box<0||p->obj[box].type!=CARGO||other<0||other==i||
               seats[other]||p->obj[other].type!=ACTOR||!*b->line)return FALSE;
        }else if(b->action==HAUL){
            if(seats[i]||!validHaul(p,j))return FALSE;
            if(skidding(route)&&route->carry.skid.peer&&seats[findObject(p,route->carry.skid.peer)])return FALSE;
        }else if(lifting(b->action)){
            if(seats[i]||b->target||route->count||b->from.angle!=b->to.angle||
               dot(sub(b->to.position,b->from.position),sub(b->to.position,b->from.position))>0)return FALSE;
        }else if(seats[i]&&(b->action==APPROACH||b->action==FACE_ACTOR))return FALSE;
        prev=b->last;
    }
    return TRUE;
}
void clearBeats(Project *p){
    p->drama.count=0;
    memset(p->reactions,0,sizeof p->reactions);
    memset(p->routes,0,sizeof p->routes);
    memset(p->drama.beats,0,sizeof p->drama.beats);
}
// Keep recent, whole entries, never fragments of UTF-16 text. The actor's
// original backstory remains separate, even after many shot transitions.
static void retain(Continuity *c,const WCHAR *who,const WCHAR *what){
    if(!*what)return;
    WCHAR entry[180];
    wsprintfW(entry,L"%s「%s」  ",who,what);
    int keep=lstrlenW(entry);
    while(lstrlenW(c->notes)+keep>=COUNT(c->notes)){
        int drop=0;
        while(c->notes[drop]&&c->notes[drop]!=L'」')drop++;
        if(c->notes[drop])drop++;
        while(c->notes[drop]==' ')drop++;
        for(int j=0;;j++){
            c->notes[j]=c->notes[drop+j];
            if(!c->notes[j])break;
        }
    }
    lstrcatW(c->notes,entry);
}
BOOL continueShot(const Project *src,Project *dest){
    if(src==dest||!validProject(src))return FALSE;
    int last=src->frames-1;
    const Beat *partial=speakingAt(src,last);
    if(partial&&partial->last>last)last=partial->first-1;
    if(last<0)return FALSE;
    *dest=*src;
    clearBeats(dest);
    for(int i=0;i<src->count;i++){
        const Object *o=&src->obj[i];
        Object *out=&dest->obj[i];
        out->base=stagePose(src,o,last,NULL);
        out->count=out->walk=0;
        memset(out->keys,0,sizeof out->keys);
        if(o->type!=ACTOR)continue;
        lstrcpyW(dest->drama.roles[i].goal,currentGoal(src,i,last+1));
        Continuity *carry=&dest->prior[i];
        carry->seat=seatAt(src,o->id,last);
        carry->cushion=0;
        sittingAt(src,o->id,last,&carry->cushion);
        for(int j=0;j<src->drama.count;j++){
            const Beat *b=&src->drama.beats[j];
            if(b->last>last)break;
            Vec listener=stagePose(src,o,b->last,NULL).position;
            Vec delta=sub(listener,beatEnd(src,b).position);
            if(b->actor==o->id||dot(delta,delta)<=81){
                const Role *speaker=&src->drama.roles[findObject(src,b->actor)];
                retain(carry,speaker->name,b->line);
            }
            if(b->actor==o->id){
                retain(carry,L"我的记忆",b->memory);
                retain(carry,L"心情",src->reactions[j].mood);
            }
            if(b->action==TUMBLE&&sawAction(src,o->id,b,listener))
                retain(carry,src->drama.roles[findObject(src,b->actor)].name,
                    src->routes[j].drop.rise?L"跌倒后自己撑起身体，重新站稳。":L"失去平衡，摔倒在地。");
            if(b->action==WALK_TO&&sawAction(src,o->id,b,listener)){
                WCHAR note[64];
                wsprintfW(note,L"走了 %d 步，在新位置站稳。",src->routes[j].walk.count);
                retain(carry,src->drama.roles[findObject(src,b->actor)].name,note);
            }
            if(b->action==STEADY_SELF&&sawAction(src,o->id,b,listener)){
                Vec shift=sub(b->to.position,b->from.position);
                retain(carry,src->drama.roles[findObject(src,b->actor)].name,
                    dot(shift,shift)>.0025f?L"受力后迅速补步，重新站稳。":L"受力后晃了一下，原地稳住了身体。");
            }
            if(b->action==STUMBLE&&sawAction(src,o->id,b,listener)){
                WCHAR note[90];
                int event=src->routes[j].brace.event;
                if(event)wsprintfW(note,event==PREPARED_PUSH?L"提前绷紧身体，接住%s从斜侧推来的一下。":
                    event==OBLIQUE_PUSH?L"被%s从斜侧推了一下，踉跄后站稳。":
                    event==PARTNER_PUSH?L"被%s推了一下肩膀，随后站稳。":
                    event==PARTNER_PULL?L"被%s抓住衣袖拉了一下，随后站稳。":L"偏身撞进%s伸出的双手，两人重新站稳。",
                    src->drama.roles[findObject(src,b->target)].name);
                else if(src->routes[j].brace.assist)
                    wsprintfW(note,L"脚下一晃，被%s扶住，两人都已站稳。",src->drama.roles[findObject(src,b->target)].name);
                else lstrcpyW(note,L"脚下一晃，自己跨步站稳了。");
                const Brace *pair=&src->routes[j].brace;
                if(pair->level){
                    const struct Recovery *f=&exchangeAt(pair,3.4f)->balance;
                    lstrcpynW(note+minI(lstrlenW(note),69),f->fall.impact?L"滑倒后用手撑地，重新起身。":f->release?L"扶墙后收步。":
                        f->steps?L"转身补步后站稳。":L"双脚原地稳住。",20);
                }
                retain(carry,src->drama.roles[findObject(src,b->actor)].name,note);
            }
            if(b->action==TEAM_LIFT&&sawAction(src,o->id,b,listener)){
                const TeamLift *t=&src->routes[j].team;
                WCHAR line[112];
                wsprintfW(line,t->crossing.lower?L"和%s合抬 %d 号箱时打滑，已把箱子放回地面，未送到 %d 号工作台。":
                    t->crossing.stride?L"和%s合抬 %d 号箱时打滑，补步站稳，已送到 %d 号工作台。":
                    L"和%s合力从地面抬起 %d 号箱，已放稳在 %d 号工作台。",
                    src->drama.roles[findObject(src,t->peer)].name,b->target,t->bench);
                retain(carry,src->drama.roles[findObject(src,b->actor)].name,line);
                int mask=t->crossing.knees;
                if(mask){
                    int subject=mask==2?t->peer:b->actor,helper=mask==1?t->peer:b->actor;
                    if(mask==3)lstrcpyW(line,L"两人都单膝撑地，各自起身站稳。");
                    else if(teamAssisted(t))
                        wsprintfW(line,L"单膝撑地，%s托住我的手，扶我起身站稳。",src->drama.roles[findObject(src,helper)].name);
                    else lstrcpyW(line,L"单膝撑地，自己起身站稳。");
                    retain(carry,src->drama.roles[findObject(src,subject)].name,line);
                }
            }
            if(b->action==HAUL&&sawAction(src,o->id,b,listener)){
                const Route *r=&src->routes[j];
                WCHAR outcome[88];
                if(skidding(r)){
                    const Footing *f=&r->carry.skid;
                    Skid end=skidAt(r,4);
                    const WCHAR *event=end.arm.first?L"同伴接住上臂":f->assist?L"同伴没够到":L"无人接应";
                    wsprintfW(outcome,L"搬运 %d 号箱时脚滑，%s，%s。",b->target,event,
                        !end.release?L"稳住后送上空台":end.arm.first?L"人站稳了，箱子落地":L"箱子落地后撑台站稳");
                }else if(dropped(r))
                    wsprintfW(outcome,L"搬运 %d 号箱时失手，箱子落地，人已退开。",b->target);
                else if(r->carry.mass>r->carry.capacity)
                    wsprintfW(outcome,L"试举 %d 号箱后松手，箱子仍在 %d 号工作台。",b->target,r->carry.pickup);
                else wsprintfW(outcome,L"把 %d 号箱搬到 %d 号工作台。",b->target,r->carry.drop);
                retain(carry,src->drama.roles[findObject(src,b->actor)].name,outcome);
            }
        }
    }
    dest->night=last>=src->night?0:MAX_FRAMES;
    dest->fog=last>=src->fog?0:MAX_FRAMES;
    dest->cut=last>=src->cut?0:MAX_FRAMES;
    for(int i=0;i<2;i++){
        Camera *c=&dest->cam[i];
        Pose base={c->eye,c->yaw,c->pitch};
        Pose end=evaluate(&base,c->keys,c->count,last);
        c->eye=end.position;c->yaw=end.angle;c->pitch=end.pose;
        c->count=0;memset(c->keys,0,sizeof c->keys);
    }
    return validProject(dest);
}
const Beat *speakingAt(const Project *p,int frame){
    const Drama *d=&p->drama;
    for(int j=0;j<d->count;j++){
        const Beat *b=&d->beats[j];
        if(b->first>frame)break;
        if(frame<=b->last)return b;
    }
    return NULL;
}
// AI performances overlay the original animation. Removing the take restores it.
Pose stagePose(const Project *p,const Object *o,int frame,Object *body){
    if(o->type==CARGO)return placedCargo(p,o,frame);
    if(o->type!=ACTOR)return atFrame(o,frame);
    if(body)*body=*o;
    const Drama *d=&p->drama;
    if(!d->count||frame<d->beats[0].first)return atFrame(o,frame);
    if(body){body->walk=0;body->count=0;}
    BOOL crossing=FALSE;
    for(int j=d->count-1;j>=0;j--){
        const Beat *b=&d->beats[j];
        if(frame<b->first)continue;
        if(b->action==WALK_TO)crossing=TRUE;
        if(teamMember(b,p->routes+j,o->id))return teamActor(b,p->routes+j,o->id,beatPhase(b,frame));
        if(b->actor!=o->id)continue;
        if(frame>=b->last)return beatEnd(p,b);
        return routePose(b,&p->routes[j],frame,body);
    }
    // A keyed extra keeps walking through a crossing until given its
    // own performance. Characters already playing a beat keep its mark.
    if(crossing&&o->walk&&o->count>1){
        if(body)*body=*o;
        return atFrame(o,frame);
    }
    return atFrame(o,d->beats[0].first);
}
static float distanceTo(Vec a,Vec b){Vec v=sub(a,b);return root(dot(v,v));}
static Vec local(const Object *o,Pose pose,Vec v){
    Vec a=turn(sub(v,pose.position),-pose.angle);
    return vec(a.x/o->size.x,a.y/o->size.y,a.z/o->size.z);
}
// Clip each axis of a segment against an oriented prop in its local coordinates.
static BOOL slab(float a,float b,float lo,float hi,float *first,float *last){
    float d=b-a;
    if(d>-.00001f&&d<.00001f)return a>=lo&&a<=hi;
    float x=(lo-a)/d,y=(hi-a)/d;
    if(x>y){float temp=x;x=y;y=temp;}
    if(x>*first)*first=x;
    if(y<*last)*last=y;
    return *first<=*last;
}
static BOOL blocked(const Project *p,int frame,Vec a,Vec b,int ignore,float pad){
    for(int i=0;i<p->count;i++){
        const Object *o=&p->obj[i];
        if((o->type!=BOX&&o->type!=COLUMN&&o->type!=CARGO&&o->type!=WORKBENCH)||o->id==ignore)continue;
        Pose pose=stagePose(p,o,frame,NULL);
        Vec u=local(o,pose,a),v=local(o,pose,b);
        float x=.5f+pad/o->size.x,y=.5f+pad/o->size.y,first=0,last=1;
        if(slab(u.x,v.x,-x,x,&first,&last)&&slab(u.y,v.y,-y,y,&first,&last)&&
           slab(u.z,v.z,0,1,&first,&last))return TRUE;
    }
    return FALSE;
}
BOOL canObserve(const Project *p,int frame,Vec a,Vec b){
    return !blocked(p,frame,a,b,0,0);
}
Pose beatEnd(const Project *p,const Beat *b){
    if(b->action==HAUL){
        const Route *r=p->routes+(b-p->drama.beats);
        if(dropped(r))return carrierAt(b,r,1);
    }
    return b->to;
}
BOOL sawAction(const Project *p,int observer,const Beat *b,Vec listener){
    if(observer==b->actor)return TRUE;
    if(b->action==STUMBLE){
        if(observer==b->target)return TRUE;
        int i=findObject(p,observer),frame=b->first+p->fps;
        if(i<0)return FALSE;
        Pose who=stagePose(p,p->obj+i,frame,NULL);
        Vec eye=add(who.position,vec(0,0,seatAt(p,observer,frame)?1.17f:1.55f));
        Vec hit=add(b->from.position,turn(vec(0,.29f,1.15f),b->from.angle));
        Vec ray=sub(hit,eye);
        return dot(ray,ray)<=196&&turn(ray,-who.angle).y>0&&canObserve(p,frame,eye,hit);
    }
    if(b->action==TEAM_LIFT&&p->routes[b-p->drama.beats].team.peer==observer)return TRUE;
    if(b->action==HAUL){
        const Route *r=p->routes+(b-p->drama.beats);
        if(skidding(r)){
            int k=findObject(p,observer);
            if(k<0)return FALSE;
            int frame=b->first+(int)((testStart(r)+.43f)*p->fps);
            Pose who=stagePose(p,p->obj+k,frame,NULL);
            Vec eye=add(who.position,vec(0,0,seatAt(p,observer,frame)?1.17f:1.55f));
            Vec shoulder=add(carrierAt(b,r,(float)(frame-b->first)/(b->last-b->first)).position,vec(0,0,1.31f));
            Vec ray=sub(shoulder,eye);
            return dot(ray,ray)<=196&&turn(ray,-who.angle).y>0&&canObserve(p,frame,eye,shoulder);
        }
        if(dropped(r)){
            // Sample the falling box while it is in view. Seeing the actor
            // later through a newly opened door does not reveal the event.
            int k=findObject(p,observer),box=findObject(p,b->target);
            if(k<0||box<0)return FALSE;
            int frame=b->first+(int)((testStart(r)+releaseDelay(r)+.20f)*p->fps);
            Pose who=stagePose(p,p->obj+k,frame,NULL);
            Vec eye=add(who.position,vec(0,0,seatAt(p,observer,frame)?1.17f:1.55f));
            Vec point=add(placedCargo(p,p->obj+box,frame).position,vec(0,0,.12f));
            Vec ray=sub(point,eye);
            return dot(ray,ray)<=196&&turn(ray,-who.angle).y>0&&
                !blocked(p,frame,eye,point,b->target,0);
        }
    }
    Vec end=beatEnd(p,b).position,delta=sub(listener,end);
    Vec eye=add(listener,vec(0,0,1.55f)),subject=add(end,vec(0,0,1.55f));
    return dot(delta,delta)<=196&&canObserve(p,b->last,eye,subject);
}
static void see(const Project *p,Observation *s,int id,Vec point,const WCHAR *name,BOOL actor){
    Vec a=s->self.position,b=point;
    float distance=distanceTo(a,b);
    int obj=findObject(p,id);
    float aim=obj>=0&&p->obj[obj].type==CARGO?.12f:obj>=0&&p->obj[obj].type==GROUND?.008f:.7f;
    a.z+=s->seated?1.17f:1.55f;b.z+=actor?(seatAt(p,id,s->frame)?1.17f:1.55f):aim;
    if(distance>14||blocked(p,s->frame,a,b,id,0))return;
    s->targets[s->count++]=(Target){id,point,distance,name,actor};
}
static void seeSeat(const Project *p,Observation *s,int id,Vec point,float yaw,float height,BOOL fixed){
    int old=s->count;
    see(p,s,id,point,L"座椅",FALSE);
    if(s->count==old)return;
    Target *t=&s->targets[old];
    t->seat=TRUE;t->occupant=seatOwner(p,id,s->frame);
    t->yaw=yaw;t->cushion=height;
    if(!s->seated&&!t->occupant&&fixed&&t->distance<=1.87f&&height>=.26f&&height<=.75f){
        Beat trial={0};Route route={0};
        trial.from=trial.to=s->self;trial.action=SIT_DOWN;
        t->canSit=planRoute(p,s,t,&trial,&route);
    }
}
void observeScene(const Project *p,int index,int frame,Observation *s){
    s->index=index;s->frame=frame;s->count=0;
    s->self=stagePose(p,&p->obj[index],frame,NULL);
    s->seated=seatAt(p,p->obj[index].id,frame);
    for(int i=0;i<p->count;i++){
        const Object *o=&p->obj[i];
        if(i==index)continue;
        if(o->type==GROUND){
            if(o->appearance&&!o->count)see(p,s,o->id,o->base.position,L"湿滑地面",FALSE);
            continue;
        }
        Pose a=stagePose(p,o,frame,NULL);
        if(o->type==STREET){
            static const Vec anchors[]={{-1.18f,1.8f,0},{1.92f,3.4f,0},{.12f,7.2f,0}};
            static const WCHAR *const names[]={L"咖啡馆外",L"临水观景处",L"林荫步道"};
            for(int j=0;j<COUNT(anchors);j++){
                Vec v=vec(anchors[j].x*o->size.x,anchors[j].y*o->size.y,0);
                see(p,s,-1-j,add(a.position,turn(v,a.angle)),names[j],FALSE);
            }
            for(int j=0;j<CAFE_TABLES*2;j++){
                Vec q=cafeChair(j);
                q=vec(q.x*o->size.x,q.y*o->size.y,q.z*o->size.z);
                float yaw=a.angle+chairYaw(j);
                if(yaw>3600)yaw-=360;
                seeSeat(p,s,SEAT_BASE-j,add(a.position,turn(q,a.angle)),yaw,.465f*o->size.z,!o->count);
            }
        }else if(o->type==CHAIR){
            seeSeat(p,s,o->id,a.position,a.angle,.465f*o->size.z,!o->count);
        }else{
            const WCHAR *name=p->drama.roles[i].name;
            see(p,s,o->id,a.position,*name?name:typeName[o->type],o->type==ACTOR);
        }
    }
}
// An invitation expires on the next decision. Neither an unrelated
// speaker nor an old memory can commit another performer to a lift.
int teamInvitation(const Project *p,const Observation *s,int cargo){
    int last=p->drama.count-1;
    if(last<0||s->seated)return 0;
    const Beat *b=p->drama.beats+last;
    if(b->action!=OFFER_LIFT||b->target!=cargo||b->last>=s->frame||
       p->reactions[last].next!=p->obj[s->index].id)return 0;
    BOOL box=FALSE,partner=FALSE;
    for(int k=0;k<s->count;k++){
        const Target *t=&s->targets[k];
        if(t->id==cargo&&t->distance<=4&&t->position.z==s->self.position.z)box=TRUE;
        if(t->actor&&t->id==b->actor&&t->distance<=6)partner=TRUE;
    }
    return box&&partner?b->actor:0;
}
// The warning is public, but only its intended listener can commit to
// the contact. Old dialogue and second-hand memories cannot trigger it.
BOOL balanceSignal(const Project *p,const Observation *s,const Target *actor){
    int j=p->drama.count-1;
    if(j<0||!actor||!actor->actor||s->seated||actor->distance>2||
       actor->position.z!=s->self.position.z||seatAt(p,actor->id,s->frame))return FALSE;
    const Beat *signal=p->drama.beats+j;
    return signal->action==UNSTEADY&&signal->actor==actor->id&&signal->last<s->frame&&
        signal->target==p->obj[s->index].id&&turn(sub(actor->position,s->self.position),-s->self.angle).y>0;
}
// An invitation names one visible partner. Evaluate the actual aisle,
// load and timing before offering the model that choice.
int availableSpotter(const Project *p,const Observation *s,int cargo){
    if(s->seated||p->drama.count>BEATS-3)return 0;
    int k=findObject(p,cargo);
    if(k<0||p->obj[k].type!=CARGO)return 0;
    Vec at=add(s->self.position,turn(vec(0,.55f,.8f),s->self.angle));
    if(distanceTo(at,placedCargo(p,p->obj+k,s->frame).position)>.001f)return 0;
    Project *trial=allocate(sizeof *trial);*trial=*p;
    int peer=0;
    if(planSkid(trial,s->index,s->frame+4*p->fps,cargo,0,TRUE,NULL)){
        int id=trial->routes[p->drama.count].carry.skid.peer;
        for(int i=0;i<s->count;i++)if(s->targets[i].actor&&s->targets[i].id==id)peer=id;
    }
    release(trial);
    return peer;
}
BOOL spotRequest(const Project *p,const Observation *s,const Target *actor){
    int j=p->drama.count-1;
    if(j<0||!actor||!actor->actor||s->seated)return FALSE;
    const Beat *b=p->drama.beats+j;
    return b->action==OFFER_SPOT&&actor->id==b->actor&&s->frame>b->last&&
        p->reactions[j].next==p->obj[s->index].id&&
        turn(sub(actor->position,s->self.position),-s->self.angle).y>0;
}
// The answer and its private memory belong to the spotter. The subsequent
// transfer belongs to the carrier. Neither is recorded if the aisle changed.
static BOOL answerSpot(Project *p,const Observation *s,const Decision *d,const Target *target){
    if(!spotRequest(p,s,target))return FALSE;
    const Beat *ask=p->drama.beats+p->drama.count-1;
    Decision answer=*d;answer.action=STAY;answer.target=0;
    Project *trial=allocate(sizeof *trial);*trial=*p;
    BOOL ok=planBeat(trial,s,&answer)&&planSkid(trial,findObject(p,ask->actor),
        s->frame+2*p->fps,ask->target,p->obj[s->index].id,d->action==SPOT,NULL);
    if(ok)*p=*trial;
    release(trial);
    return ok;
}
BOOL planBeat(Project *p,const Observation *s,const Decision *d){
    Drama *dr=&p->drama;
    int duration=(lifting(d->action)?5:2)*p->fps;
    if(dr->count>=BEATS||s->frame<0||s->frame+duration>60*p->fps||
       (dr->count&&s->frame<=dr->beats[dr->count-1].last)||(U32)d->action>STAND_CLEAR||
       !TEXT_OK(d->line)||!TEXT_OK(d->memory)||!validReaction(&d->reaction))return FALSE;
    const Target *target=NULL;
    for(int j=0;j<s->count;j++)if(s->targets[j].id==d->target)target=&s->targets[j];
    if(d->reaction.next){
        BOOL present=FALSE;
        for(int j=0;j<s->count;j++)if(s->targets[j].actor&&s->targets[j].id==d->reaction.next)present=TRUE;
        if(!present)return FALSE;
    }
    if(d->via&&(d->action!=WALK_TO||d->via==d->target))return FALSE;
    if(d->action==SPOT||d->action==STAND_CLEAR)return answerSpot(p,s,d,target);
    if(d->action==WALK_TO){
        int j=dr->count;
        if(!target)return FALSE;
        if(d->via){
            const Target *via=NULL;
            for(int k=0;k<s->count;k++)if(s->targets[k].id==d->via)via=s->targets+k;
            if(!via)return FALSE;
            Project *trial=allocate(sizeof *trial);*trial=*p;
            BOOL ok=planWalk(trial,s->index,s->frame,via->position,via->id)&&
                extendWalk(trial,s->index,s->frame-1,target->position,target->id);
            if(ok)*p=*trial;
            release(trial);
            if(!ok)return FALSE;
        }else if(!planWalk(p,s->index,s->frame,target->position,target->id))return FALSE;
        lstrcpyW(dr->beats[j].line,d->line);lstrcpyW(dr->beats[j].memory,d->memory);
        p->reactions[j]=d->reaction;
        return TRUE;
    }
    if(d->action==OFFER_SPOT&&(!target||!*d->line||!d->reaction.next||
       d->reaction.next!=availableSpotter(p,s,d->target)))return FALSE;
    if(d->target&&(!target||d->action==STAY||lifting(d->action)))return FALSE;
    if(d->action==UNSTEADY&&(!target||!target->actor||target->distance>2||!*d->line||
       s->seated||seatAt(p,target->id,s->frame)||d->reaction.next!=d->target||
       target->position.z!=s->self.position.z))return FALSE;
    if(d->action==STUMBLE){
        int answer=dr->count+1;
        if(!balanceSignal(p,s,target)||!planBrace(p,findObject(p,d->target),p->obj[s->index].id,
                s->frame,TRUE,NULL))return FALSE;
        // The second walk belongs to the person reaching out. The last
        // beat is shared and names the person who lost balance.
        lstrcpyW(dr->beats[answer].line,d->line);
        lstrcpyW(dr->beats[answer].memory,d->memory);
        p->reactions[answer]=d->reaction;
        return TRUE;
    }
    if(d->action==TEAM_LIFT){
        int peer=teamInvitation(p,s,d->target),first=dr->count;
        if(!peer||!planTeam(p,s->index,peer,d->target,s->frame,d->liftStrategy,NULL))return FALSE;
        // Speak the answer while taking position, before hands meet rails.
        lstrcpyW(dr->beats[first].line,d->line);lstrcpyW(dr->beats[first].memory,d->memory);
        p->reactions[first]=d->reaction;
        return TRUE;
    }
    if(d->action==OFFER_LIFT){
        int box=findObject(p,d->target),peer=findObject(p,d->reaction.next);
        if(!target||box<0||p->obj[box].type!=CARGO||!d->reaction.next||!*d->line||
           peer<0||peer==s->index||s->seated||seatAt(p,d->reaction.next,s->frame)||
           target->position.z!=s->self.position.z||target->distance>5)return FALSE;
        for(int k=0;k<s->count;k++)if(s->targets[k].id==d->reaction.next)target=s->targets+k;
        if(!target->actor||target->distance>6)return FALSE;
    }
    if(d->action==HAUL){
        if(!target||s->seated||!planHaul(p,s->index,s->frame,d->target,0,NULL))return FALSE;
        Beat *haul=&dr->beats[dr->count-1];
        lstrcpyW(haul->line,d->line);lstrcpyW(haul->memory,d->memory);
        p->reactions[dr->count-1]=d->reaction;
        return TRUE;
    }
    if(!target&&(d->action==APPROACH||d->action==FACE_ACTOR))return FALSE;
    Beat b={0};
    b.actor=p->obj[s->index].id;b.target=d->target;b.action=d->action;
    b.first=s->frame;b.last=b.first+duration-1;b.from=b.to=s->self;
    lstrcpyW(b.line,d->line);lstrcpyW(b.memory,d->memory);
    Route route={0};
    if(d->action==STAND_UP){
        if(!s->seated||d->target||!planStand(p,s,&b))return FALSE;
    }else if(s->seated){
        if(d->action!=STAY&&d->action!=GREET)return FALSE;
    }else{
        if(d->action==SIT_DOWN&&(!target||!target->seat||!target->canSit||
           seatOwner(p,target->id,s->frame)))return FALSE;
        if(target&&d->action!=OFFER_LIFT&&d->action!=OFFER_SPOT&&!planRoute(p,s,target,&b,&route))return FALSE;
    }
    if(!poseOK(b.to))return FALSE;
    p->reactions[dr->count]=d->reaction;
    p->routes[dr->count]=route;
    dr->beats[dr->count++]=b;
    if(lifting(b.action)&&p->frames<b.last+1){
        if(p->cut==p->frames)p->cut=b.last+1;
        if(p->night==p->frames)p->night=b.last+1;
        if(p->fog==p->frames)p->fog=b.last+1;
    }
    p->frames=maxI(p->frames,b.last+1);
    return TRUE;
}
// Local response for offline rehearsals. The online model receives the
// same observed event and is free to choose any valid action instead.
BOOL respondToDrop(Project *p,int index){
    int j=p->drama.count-1;
    if(j<0||(U32)index>=(U32)p->count||p->obj[index].type!=ACTOR)return FALSE;
    const Beat *b=p->drama.beats+j;
    if(b->action!=HAUL||!dropped(p->routes+j)||b->actor==p->obj[index].id)return FALSE;
    int frame=b->last+1;
    if(frame+2*p->fps>60*p->fps)return FALSE;
    Pose observer=stagePose(p,p->obj+index,b->last,NULL);
    if(!sawAction(p,p->obj[index].id,b,observer.position))return FALSE;
    Observation *s=allocate(sizeof *s);
    observeScene(p,index,frame,s);
    const Target *target=NULL;
    for(int i=0;i<s->count;i++)if(s->targets[i].id==b->actor)target=s->targets+i;
    BOOL ok=FALSE;
    if(target&&target->distance<=6){
        Decision d={0};
        d.target=b->actor;d.reaction.next=b->actor;
        d.action=s->seated?STAY:FACE_ACTOR;
        if(s->seated)d.target=0;
        if(!s->seated&&target->distance>1.32f&&target->distance<=3.5f){
            Beat trial={0};Route path={0};
            trial.from=trial.to=s->self;trial.action=APPROACH;
            if(planRoute(p,s,target,&trial,&path)&&trial.action==APPROACH&&
               distanceTo(trial.to.position,target->position)<1.32f)d.action=APPROACH;
        }
        lstrcpyW(d.line,d.action==APPROACH?L"没砸到脚吧？我来帮你。":L"你没事吧？先别急着搬。");
        lstrcpyW(d.memory,L"我看到箱子掉了，得先确认他有没有受伤。");
        lstrcpyW(d.reaction.mood,L"担心");
        lstrcpyW(d.reaction.goal,L"确认对方安全，再决定是否一起搬。");
        int old=p->frames;
        ok=planBeat(p,s,&d);
        if(ok&&p->frames>old){
            if(p->cut==old)p->cut=p->frames;
            if(p->night==old)p->night=p->frames;
            if(p->fog==old)p->fog=p->frames;
        }
    }
    release(s);return ok;
}
BOOL rehearse(Rehearsal *job,Completion complete){
    Project *p=&job->project;
    int actor=job->index,frame=job->start;
    if(!validProject(p)||actor<0||actor>=p->count||p->obj[actor].type!=ACTOR||
       job->rounds<1||job->rounds>30||frame<0||frame>60*p->fps-2*p->fps*job->rounds||
       job->rounds+p->drama.count>BEATS||
       (p->drama.count&&frame<=p->drama.beats[p->drama.count-1].last)){
        lstrcpyW(job->error,L"镜头没有足够的剩余时间。请清空排演、缩短轮次或新建镜头。");
        return FALSE;
    }
    Observation *s=allocate(sizeof *s);
    WCHAR *request=allocate(REQUEST_CHARS*sizeof(WCHAR)),*reply=allocate(RESPONSE_BYTES*sizeof(WCHAR));
    BOOL ok=TRUE;
    for(int i=0;i<job->rounds;i++){
        Decision d={0};
        job->current=actor;
        if(frame+2*p->fps>60*p->fps){
            lstrcpyW(job->error,L"镜头剩余时间不足两秒，已停止请求。可保留已完成的排演。");
            ok=FALSE;break;
        }
        if(job->channels)job->provider=job->channels[actingChannel(p,actor)];
        observeScene(p,actor,frame,s);
        if(job->stop||!makeRequest(p,s,job->provider.model,request)||!complete(job,request,reply)||
           job->stop||!readDecision(reply,&d)||!planBeat(p,s,&d)){
            if(!*job->error)lstrcpyW(job->error,L"模型输出不符合动作格式，或选择了不可见目标。未写入本次排演。");
            ok=FALSE;break;
        }
        InterlockedIncrement(&job->completed);
        frame=p->drama.beats[p->drama.count-1].last+1;
        // Addressed actors can answer immediately. An actor who has waited
        // a full extra cycle gets priority, so two speakers cannot starve a cast.
        int requested=job->open?findObject(p,d.reaction.next):-1;
        int next=-1,cast=0,oldest=BEATS,waiting=-1;
        for(int k=1;k<=p->count;k++){
            int idx=(actor+k)%p->count;
            if(p->obj[idx].type!=ACTOR)continue;
            if(next<0)next=idx;
            ++cast;
            int last=p->drama.count-1;
            while(last>=0&&p->drama.beats[last].actor!=p->obj[idx].id)--last;
            if(last<oldest){oldest=last;waiting=idx;}
        }
        actor=requested>=0?requested:next;
        if(job->open&&p->drama.count-1-oldest>=2*cast)actor=waiting;
    }
    release(reply);release(request);release(s);
    return ok&&validProject(p);
}
