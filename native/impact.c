#include "tumble.h"
#include "team.h"
#include "skid.h"

static Vec local(const DropMap *m,Vec v){
    return vec(m->c*v.x+m->s*v.y,m->c*v.y-m->s*v.x,v.z);
}
static Vec global(const DropMap *m,Vec v){
    return vec(m->c*v.x-m->s*v.y,m->s*v.x+m->c*v.y,v.z);
}
void deformDrop(const DropMap *m,Vec *point,Vec *normal){
    Vec base=local(m,sub(*point,m->origin)),out=base,dir=local(m,*normal);
    warpGel(m,base,&out,&dir);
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
    *point=add(m->origin,global(m,out));
    *normal=unit(global(m,dir));
}
static void setupScene(DropScene *s,const Project *p,int index,const Beat *b){
    const Object *actor=p->obj+index;
    const Shape *shape=&p->profiles[index].shape;
    const Route *r=&p->routes[b-p->drama.beats];
    s->cue=r->drop;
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
        if(b->actor==actor)return b->action==TUMBLE?b:NULL;
        const Route *route=p->routes+j;
        if((b->target==actor&&b->action==STUMBLE)||teamMember(b,route,actor)||skidPeer(b,route,actor))return NULL;
    }
    return NULL;
}
const DropSample *dropPose(const Project *p,int i,const Beat *b,int frame,DropMap *map){
    DropScene *s=&map->scene;
    setupScene(s,p,i,b);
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
BOOL validDrop(const Project *p,int j,int index){
    const Beat *b=p->drama.beats+j;
    const Route *r=p->routes+j;
    const Object *o=p->obj+index;
    Vec delta=sub(b->from.position,b->to.position);
    return !b->target&&!r->count&&!r->cushion&&b->last-b->first==DROP_SECONDS*p->fps&&
        (U32)r->drop.direction<DROP_DIRECTIONS&&r->drop.level>=1&&r->drop.level<=3&&
        !dot(delta,delta)&&b->from.angle==b->to.angle&&!b->from.pose&&!b->to.pose&&
        o->size.x==1&&o->size.y==1&&o->size.z==1;
}
BOOL planDrop(Project *p,int i,int first,int direction,int level){
    int n=p->drama.count;
    if((U32)i>=(U32)p->count||p->obj[i].type!=ACTOR||n>=BEATS||
        first<0||first>=p->fps*60-DROP_SECONDS*p->fps||(n&&p->drama.beats[n-1].last>=first)||
        (U32)direction>=DROP_DIRECTIONS||level<1||level>3)return FALSE;
    int id=p->obj[i].id;
    if(seatAt(p,id,first)||lastDrop(p,id,first))return FALSE;
    Pose mark=stagePose(p,p->obj+i,first,NULL);
    mark.pose=0;
    int last=first+DROP_SECONDS*p->fps;
    Project *trial=allocate(sizeof *trial);*trial=*p;
    trial->drama.beats[n]=(Beat){id,0,TUMBLE,first,last,mark,mark};
    trial->routes[n]=(Route){.drop={direction,level}};
    trial->reactions[n]=(Reaction){0};
    trial->drama.count++;
    if(last>=p->frames){
        if(p->cut==p->frames)trial->cut=last+1;
        if(p->night==p->frames)trial->night=last+1;
        if(p->fog==p->frames)trial->fog=last+1;
        trial->frames=last+1;
    }
    BOOL ok=validProject(trial);
    if(ok)*p=*trial;
    release(trial);
    return ok;
}
