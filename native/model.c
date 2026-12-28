#include "core.h"
#include "cargo.h"
#include "haul.h"
#include "team.h"
#include "brace.h"
#include "tumble.h"
#include "forward.h"
#include "walk.h"

const WCHAR *const typeName[TYPES]={L"方块",L"地面",L"圆柱",L"演员",L"海港街区",L"座椅",L"工作台",L"搬运箱"};
float sine(float x){
    x-=((int)(x/(2*PI)))*(2*PI);
    if(x>PI)x-=2*PI;
    if(x< -PI)x+=2*PI;
    if(x>PI/2)x=PI-x;
    if(x< -PI/2)x=-PI-x;
    float a=x*x;
    return x*(1+a*(-.16666667f+a*(.00833333f+a*(-.00019841f+a*(.000002756f-a*.000000025f)))));
}
Vec turn(Vec v,float yaw){
    float s=sine(yaw*DEG),c=cosine(yaw*DEG);
    return vec(v.x*c-v.y*s,v.y*c+v.x*s,v.z);
}
U32 mixColor(U32 a,U32 b,int t){
    U32 u=(U32)limit(t,0,256);
    U32 rb=((a&0xff00ff)*(256-u)+(b&0xff00ff)*u)>>8;
    U32 g=((a&0xff00)*(256-u)+(b&0xff00)*u)>>8;
    return (rb&0xff00ff)|(g&0xff00);
}
int findObject(const Project *p,int id){
    for(int i=0;i<p->count;i++)if(p->obj[i].id==id)return i;
    return -1;
}
int insertObject(Project *p,int type,Vec at){
    if(p->count>=OBJECTS || p->nextId>=1000000 || type<0 || type>=TYPES)return -1;
    static const U32 palette[]={0xe59059,0xbcbaa0,0x37a297,0xae5735,0xe9bc85,0x784634,0xa97a51,0xb68552};
    Object *o=&p->obj[p->count];
    memset(o,0,sizeof *o);
    o->id=p->nextId++;
    if(type==ACTOR){
        o->appearance=o->id&1;
        p->profiles[p->count].image=CHANNELS-1;
        Role *role=&p->drama.roles[p->count];
        wsprintfW(role->name,L"演员%d",o->id);
        lstrcpyW(role->identity,L"刚到这里的旅人");
        lstrcpyW(role->goal,L"先观察周围，再主动了解遇到的人。");
    }
    o->type=type;
    o->color=palette[type];
    o->size=type==GROUND?vec(6,6,1):vec(1,1,1);
    if(type==WORKBENCH)o->size=vec(.916f,.50f,.80f);
    if(type==CARGO){
        o->size=vec(.73f,.30f,.245f);
        o->base.pose=14; // The cargo object's scalar control is its mass in kg.
    }
    o->base.position=at;
    return p->count++;
}
// Reuse only the costume and physical appearance across independently
// scripted scenes. Do not carry over the provider, memory or motion.
void copyLook(Project *dest,int to,const Project *src,int from){
    dest->obj[to].appearance=src->obj[from].appearance;
    dest->obj[to].color=src->obj[from].color;
    dest->profiles[to].shape=src->profiles[from].shape;
    dest->profiles[to].physique=src->profiles[from].physique;
    dest->profiles[to].photo=src->profiles[from].photo;
    dest->faces[to]=src->faces[from];
    lstrcpynW(dest->profiles[to].style,src->profiles[from].style,COUNT(dest->profiles[to].style));
}
void removeObject(Project *p,int index){
    if(index<0 || index>=p->count)return;
    if(p->obj[index].type==ACTOR||usesCargo(p,p->obj[index].id)||usedSeat(p,&p->obj[index]))clearBeats(p);
    for(int j=0;j<p->count;j++){
        Continuity *carry=&p->prior[j];
        if(carry->seat==p->obj[index].id||(carry->seat<0&&p->obj[index].type==STREET)){
            carry->seat=0;carry->cushion=0;
        }
    }
    for(int i=index+1;i<p->count;i++){
        p->obj[i-1]=p->obj[i];
        p->drama.roles[i-1]=p->drama.roles[i];
        p->prior[i-1]=p->prior[i];
        p->profiles[i-1]=p->profiles[i];
        p->faces[i-1]=p->faces[i];
    }
    memset(&p->drama.roles[p->count-1],0,sizeof(Role));
    memset(&p->profiles[p->count-1],0,sizeof(Profile));
    memset(&p->faces[p->count-1],0,sizeof(FaceSet));
    memset(&p->prior[p->count-1],0,sizeof(Continuity));
    memset(&p->obj[--p->count],0,sizeof(Object));
}
static float angleMix(float a,float b,float f){
    float d=b-a;
    while(d>180)d-=360;
    while(d< -180)d+=360;
    return a+f*d;
}
Pose evaluate(const Pose *base,const Key *keys,int count,int frame){
    if(!count)return *base;
    if(frame<=keys[0].frame)return keys[0].pose;
    for(int i=1;i<count;i++){
        const Key *a=&keys[i-1],*b=&keys[i];
        if(frame<b->frame){
            if(a->hold)return a->pose;
            float t=(float)(frame-a->frame)/(float)(b->frame-a->frame);
            Pose v={mixV(a->pose.position,b->pose.position,t),angleMix(a->pose.angle,b->pose.angle,t),
                a->pose.pose+t*(b->pose.pose-a->pose.pose)};
            return v;
        }
    }
    return keys[count-1].pose;
}
Pose atFrame(const Object *o,int frame){return evaluate(&o->base,o->keys,o->count,frame);}
int setKey(Key *keys,int *count,int frame,Pose pose,int hold){
    int i=0;
    while(i<*count && keys[i].frame<frame)i++;
    if(i>=*count || keys[i].frame!=frame){
        if(*count==KEYS)return -1;
        for(int k=*count;k>i;k--)keys[k]=keys[k-1];
        ++*count;
    }
    keys[i]=(Key){frame,hold,pose};
    return i;
}
int delKey(Key *keys,int *count,int frame){
    for(int i=0;i<*count;i++)if(keys[i].frame==frame){
        for(int j=i+1;j<*count;j++)keys[j-1]=keys[j];
        keys[--*count]=(Key){0};
        return 1;
    }
    return 0;
}
void changeDuration(Project *p,int frameCount){
    p->frames=limit(frameCount,1,60*p->fps);
    // Events beyond the end stay in the document for non-destructive trimming.
}
static Vec followOrigin(const Camera *c,Pose a){
    return add(a.position,c->mode==CHASE?turn(c->offset,a.angle):c->offset);
}
View cameraAt(const Project *p,int frame,int which){
    const Camera *c=&p->cam[which];
    Pose base={c->eye,c->yaw,c->pitch};
    Pose pose=evaluate(&base,c->keys,c->count,frame);
    float pitch=pose.pose*DEG;
    Vec dir=turn(vec(0,cosine(pitch),sine(pitch)),pose.angle);
    View v={pose.position,add(pose.position,dir),c->fov,0};
    if(c->mode==FREE)return v;
    int i=findObject(p,c->target);
    if(i<0){v.missing=1;return v;}
    const Object *o=&p->obj[i];
    Pose target=stagePose(p,o,frame,NULL);
    v.aim=add(target.position,vec(0,0,(o->type==ACTOR?1.12f-.37f*sittingAt(p,o->id,frame,NULL):.5f)*o->size.z));
    if(c->mode>=CHASE){
        v.eye=followOrigin(c,target);
        if(c->smooth>0){
            // Seek and playback always evaluate the same fixed-step recurrence.
            float gain=1.f/(1+c->smooth*(float)p->fps);
            v.eye=followOrigin(c,stagePose(p,o,0,NULL));
            for(int k=1;k<=frame;k++)v.eye=mixV(v.eye,followOrigin(c,stagePose(p,o,k,NULL)),gain);
        }
    }
    return v;
}
void setup(Project *p,int sample){
    memset(p,0,sizeof *p);
    p->lightAngle=0;p->nextId=1;p->fps=24;p->frames=120;p->cut=sample?48:MAX_FRAMES;
    p->night=sample?72:MAX_FRAMES;p->fog=p->night;
    Camera *a=&p->cam[0];
    a->eye=vec(1.45f,-6.9f,2.15f);
    a->pitch=-4;a->yaw=9;a->fov=50;
    a->offset=vec(0,-3.8f,2.1f);
    p->cam[1]=*a;
    p->cam[1].eye=vec(-3,-5,2);p->cam[1].yaw=-26;
    if(!sample)return;
    a->eye=vec(1.26f,-5.8f,1.38f);
    a->pitch=-4.8f;a->yaw=11;a->fov=36;
    p->cam[1].offset=vec(-.94f,-3.99f,1.48f);
    p->cam[1].fov=35;
    insertObject(p,STREET,vec(0,0,0));
    Object *actor=&p->obj[insertObject(p,ACTOR,vec(-.70f,-1,0))];
    actor->walk=1;
    setKey(actor->keys,&actor->count,0,actor->base,0);
    Pose end=actor->base;end.position.y=6;
    setKey(actor->keys,&actor->count,119,end,0);
    Object *friend=&p->obj[insertObject(p,ACTOR,vec(.73f,2.9f,0))];
    friend->color=0x456662;friend->base.angle=148;
    Role *roles=p->drama.roles;
    lstrcpyW(roles[1].name,L"林舟");
    lstrcpyW(roles[1].identity,L"离乡五年的修船师，话少，擅长听出船的异响。");
    lstrcpyW(roles[1].goal,L"找到留在港口的妹妹，问清老渡船的去向。");
    lstrcpyW(roles[1].memory,L"临行前把船钥匙交给了妹妹。");
    lstrcpyW(roles[2].name,L"林夏");
    lstrcpyW(roles[2].identity,L"港口咖啡馆老板，林舟的妹妹，直率又念旧。");
    lstrcpyW(roles[2].goal,L"在入夜前说服哥哥留下来修船。");
    lstrcpyW(roles[2].memory,L"老渡船仍停在对岸，钥匙一直随身带着。");
    lstrcpyW(p->drama.direction,L"兄妹在码头意外重逢。让他们从试探到认出对方，不要直接复述背景。");
    p->cam[1].target=a->target=actor->id;
    p->cam[1].mode=CHASE;p->cam[1].smooth=.15f;
}
static BOOL range(float v,float low,float high){return v>=low && v<=high;}
static BOOL validVec(Vec v,float low,float high){
    return range(v.x,low,high)&&range(v.y,low,high)&&range(v.z,low,high);
}
static BOOL validPose(Pose v){
    return validVec(v.position,-500,500)&&range(v.angle,-3600,3600)&&range(v.pose,-89,89);
}
static BOOL track(const Key *k,int n){
    if(n<0 || n>KEYS)return FALSE;
    for(int i=0;i<n;i++){
        if(!validPose(k[i].pose)||k[i].frame<0||k[i].frame>=MAX_FRAMES||
           (i&&k[i-1].frame>=k[i].frame)||(U32)k[i].hold>1)return FALSE;
    }
    return TRUE;
}
BOOL validObject(const Object *o){
    if(o->type==CARGO&&(o->count||o->size.x!=.73f||o->size.y!=.30f||
        o->size.z!=.245f||o->base.pose<1||o->base.pose>40))return FALSE;
    if(o->type==WORKBENCH&&(o->count||o->size.x!=.916f||o->size.y!=.50f||o->size.z!=.80f))return FALSE;
    return (U32)o->type<TYPES && o->id>0 && o->id<1000000 &&
        validPose(o->base) && validVec(o->size,.05f,50) && (U32)o->walk<=1 && (U32)o->appearance<=1 &&
        !o->originalAuthor[63] && (U32)o->privateOnly<=1 && o->color<=0xffffff && track(o->keys,o->count) && (U32)o->revision<=1000000;
}
BOOL validProject(const Project *p){
    if(!range(p->lightAngle,-3600,3600))return FALSE;
    if((p->fps!=24&&p->fps!=25&&p->fps!=30)||p->frames<=0||p->frames>60*p->fps||
        (U32)p->cut>MAX_FRAMES||(U32)p->night>MAX_FRAMES||(U32)p->fog>MAX_FRAMES||
        (U32)p->season>3||(U32)p->count>OBJECTS||p->nextId<1||p->nextId>1000000)return FALSE;
    if(!validDrama(p))return FALSE;
    int streets=0;
    for(int i=0;i<p->count;i++){
        const Object *o=&p->obj[i];
        if(!validObject(o)||o->id>=p->nextId||findObject(p,o->id)!=i)return FALSE;
        if(o->type==STREET&&++streets>1)return FALSE;
    }
    // Recheck recorded paths only after all IDs, key tracks and action
    // windows are safe to sample. A new obstacle must not cause clipping.
    for(int j=0;j<p->drama.count;j++){
        const Beat *b=p->drama.beats+j;
        if(b->action==HAUL&&!haulClear(p,findObject(p,b->actor),b,p->routes+j))return FALSE;
        if(b->action==TEAM_LIFT&&!teamClear(p,j))return FALSE;
        if(b->action==STUMBLE&&!braceClear(p,j))return FALSE;
        if(b->action==TUMBLE&&p->routes[j].drop.rise&&!riseClear(p,j))return FALSE;
        if(b->action==STEADY_SELF&&!balanceClear(p,j))return FALSE;
        if(b->action==WALK_TO&&!walkClear(p,j))return FALSE;
    }
    for(int i=0;i<2;i++){
        const Camera *c=&p->cam[i];
        if(!validVec(c->eye,-500,500)||!validVec(c->offset,-100,100)||!range(c->smooth,0,5)||
           !range(c->yaw,-3600,3600)||!range(c->pitch,-89,89)||!range(c->fov,15,105)||
           (U32)c->mode>OFFSET||(U32)c->target>=1000000||!track(c->keys,c->count))return FALSE;
    }
    return TRUE;
}
