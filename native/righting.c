#include "righting.h"
#include "drama.h"

static float reach(Vec v){return root(dot(v,v));}
static float ramp(float t,float start,float end){
    float u=clamp((t-start)/(end-start),0,1);
    return u*u*(3-2*u);
}
static Vec flat(Vec v){return vec(v.x,v.y,0);}
static Vec here(const Righting *r,float x,float y,float z){
    return add(r->origin,add(mul(r->right,x),add(mul(r->front,y),vec(0,0,z))));
}
static Vec bend(Vec start,Vec end,float a,float b,Vec pole){
    Vec d=sub(end,start),axis=unit(d);
    float span=clamp(reach(d),a-b+.001f,a+b);
    float along=.5f*(span+(a*a-b*b)/span);
    Vec side=unit(sub(pole,mul(axis,dot(axis,pole))));
    return add(start,add(mul(axis,along),mul(side,root(clamp(a*a-along*along,0,1)))));
}
// The actual trunk and the loaded side at rest determine the path.
// A blocked standing column or very low traction leaves the actor down.
static void choose(Righting *r,const DropScene *s,const DropSample *f){
    *r=(Righting){0};
    Vec hip=mixV(f->pos[0],f->pos[1],.5f);
    r->origin=flat(hip);
    Vec x=unit(flat(f->torso.right));
    Vec facing=cross(vec(0,0,1),x);
    r->yaw=stageHeading(vec(0,0,0),facing,0);
    r->front=turn(vec(0,1,0),r->yaw);
    r->right=turn(vec(1,0,0),r->yaw);
    r->mode=hip.z>.28f*s->height&&f->torso.up.z>.44f?RISE_BRACED:
        f->torso.front.z>0?RISE_SEATED:RISE_PRONE;
    r->lead=f->pad[D_KNEE].force>f->pad[D_KNEE+1].force?1:0;
    r->distance=(r->mode==RISE_BRACED?-.24f:r->mode==RISE_SEATED?.37f:-.05f)*s->height;
    r->mark=here(r,0,r->distance,0);
    if(s->friction<.135f||f->speed>1.1f||!f->contacts)r->mode=RISE_WAIT;
    for(int i=0;i<s->count;i++){
        const SolidBox *b=s->box+i;
        if(b->centre.z-b->half.z>1.87f*s->height)continue;
        Vec d=sub(r->mark,b->centre);
        float a=d.x*b->c+d.y*b->s,v=d.y*b->c-d.x*b->s;
        float margin=.32f*s->width;
        if(a*a<(b->half.x+margin)*(b->half.x+margin)&&v*v<(b->half.y+margin)*(b->half.y+margin))
            r->mode=RISE_WAIT;
    }
    r->start=*f;
    for(int i=0;i<D_COUNT;i++)r->goal[i]=f->pos[i];
}

static void legs(Righting *r,const DropScene *s,int k,float t,float up){
    float side=k?1.f:-1.f,w=s->width,h=s->height;
    int lead=k==r->lead,back=r->mode==RISE_SEATED,wall=r->mode==RISE_BRACED;
    const Vec *p=r->start.pos;
    Vec *g=r->goal;
    Vec hip=g[D_HIP+k];
    float a=reach(sub(p[D_HIP+k],p[D_KNEE+k])),b=reach(sub(p[D_KNEE+k],p[D_ANKLE+k]));
    float plant=back?ramp(t,.28f+(lead?0:.22f),1.48f+(lead?0:.25f)):
        ramp(t,lead?1.04f:1.91f,lead?1.92f:2.71f);
    Vec foot=here(r,.105f*w*side,r->distance+.045f*side,.092f*h);
    Vec toe=add(foot,add(mul(r->front,.163f*w),vec(0,0,-.055f*h)));
    Vec knee,ankle,tip;
    if(back){
        // Curl up behind the heels. Draw the two feet in separately
        // while the ischia and then the palms still carry the trunk.
        ankle=mixV(p[D_ANKLE+k],foot,plant);
        tip=mixV(p[D_TOE+k],toe,plant);
        float swing=4*plant*(1-plant);
        ankle.z+=.046f*h*swing;
        tip.z+=.057f*h*swing;
        Vec pole=add(r->front,add(mul(r->right,.13f*side),vec(0,0,1-up)));
        knee=bend(hip,ankle,a,b,pole);
    }else{
        Vec pad=here(r,side*.128f*w,(wall?.06f:-.308f)*h,.06f*w);
        if(wall)pad=p[D_KNEE+k];
        knee=mixV(p[D_KNEE+k],pad,ramp(t,.58f,1.48f));
        Vec heel=add(knee,mul(r->front,-b));
        heel.z=.125f*h;
        ankle=mixV(p[D_ANKLE+k],heel,ramp(t,.48f,1.28f));
        tip=add(ankle,mul(r->front,-.12f*w));tip.z=.036f*h;
        tip=mixV(p[D_TOE+k],tip,ramp(t,.35f,1.05f));
        // Unload one knee, swing its foot clear of the ground and
        // establish a sole contact before unloading the opposite side.
        float arc=4*plant*(1-plant);
        ankle=mixV(ankle,foot,plant);
        ankle.z+=.11f*h*arc;
        ankle=add(ankle,mul(r->right,.088f*w*side*arc));
        tip=mixV(tip,toe,plant);
        tip.z+=.085f*h*arc;
        tip=add(tip,mul(r->right,.118f*w*side*arc));
        Vec pole=add(r->front,mul(r->right,side*(.12f+arc*.76f)));
        knee=mixV(knee,bend(hip,ankle,a,b,pole),ramp(plant,.02f,.89f));
    }
    g[D_KNEE+k]=mixV(p[D_KNEE+k],knee,ramp(t,0,.57f));
    g[D_ANKLE+k]=ankle;g[D_TOE+k]=tip;
}

static void arms(Righting *r,const DropScene *s,int k,float t,float up){
    float side=k?1.f:-1.f,w=s->width,h=s->height;
    int back=r->mode==RISE_SEATED,wall=r->mode==RISE_BRACED;
    const Vec *p=r->start.pos;
    Vec *g=r->goal;
    Vec shoulder=g[D_SHOULDER+k];
    float a=reach(sub(p[D_SHOULDER+k],p[D_ELBOW+k])),b=reach(sub(p[D_ELBOW+k],p[D_WRIST+k]));
    float reachOut=ramp(t,.04f,.54f);
    float lift=ramp(t,back?1.46f:1.5f,back?2.25f:2.46f);
    if(wall)lift=ramp(t,.56f,1.4f);
    Vec wrist=here(r,.302f*side*w,(back?-.232f:.356f)*h,.036f*w);
    Vec palm=add(wrist,mul(r->front,(back?-.091f:.091f)*h));palm.z=.019f*w;
    if(wall){wrist=p[D_WRIST+k];palm=p[D_HAND+k];}
    wrist=mixV(p[D_WRIST+k],wrist,reachOut);
    palm=mixV(p[D_HAND+k],palm,reachOut);
    Vec counter=add(shoulder,add(mul(r->right,side*.124f*w),add(mul(r->front,.302f*h),vec(0,0,-.396f*h))));
    Vec extension=add(counter,add(mul(r->front,.097f*h),vec(0,0,-.039f*h)));
    wrist=mixV(wrist,counter,lift);
    palm=mixV(palm,extension,lift);
    Vec pole=add(mul(r->right,side*.77f),mul(r->front,-1));
    Vec elbow=mixV(p[D_ELBOW+k],bend(shoulder,wrist,a,b,pole),ramp(t,.02f,.62f));
    float swing=ramp(up,.05f,1);
    Vec upper=add(mul(r->right,.042f*side*w),add(mul(r->front,(side*.036f-.036f)*h),vec(0,0,-.31f*h)));
    Vec rest=add(shoulder,mul(unit(upper),a));
    Vec fore=add(mul(r->right,-.016f*side),add(mul(r->front,k?.655f:.165f),vec(0,0,k?-.756f:-.986f)));
    Vec end=add(rest,mul(unit(fore),b));
    g[D_ELBOW+k]=mixV(elbow,rest,swing);
    g[D_WRIST+k]=mixV(wrist,end,swing);
    g[D_HAND+k]=mixV(palm,add(end,add(mul(r->front,.016f*h),vec(0,0,-.104f*h))),swing);
}

// A feedback clock waits for purchase at the hands and feet. The goals
// drive damped motors. The solver is free to miss them under constraints.
BOOL directRise(Righting *r,const DropScene *s,DropSample *f,int elapsed){
    // A rolling shoulder can still be moving at the nominal start.
    // Re-check support before committing to a path from a moving fall.
    // Leave time to finish under the existing foot-force and speed limits.
    if(elapsed==1||(s->entry.mass&&r->mode==RISE_WAIT&&elapsed<=DROP_HZ/3&&
        elapsed%(DROP_HZ/20)==0&&f->contacts>=2&&f->speed<.45f))choose(r,s,f);
    f->strategy=r->mode;
    if(r->mode==RISE_WAIT)return FALSE;
    int back=r->mode==RISE_SEATED,wall=r->mode==RISE_BRACED;
    float h=s->height,w=s->width;
    float t=r->time;
    float support=0;
    for(int k=0;k<2;k++){
        support+=f->pad[D_HAND+k].force+f->pad[D_WRIST+k].force;
    }
    float traction=clamp((s->friction-.135f)*2,0,1);
    float speed=.89f+.17f*traction+.035f*(3-s->cue.level);
    if(t>.57f&&t<.83f&&support<1&&!wall)speed*=.69f;
    if(t>2.14f&&t<2.57f&&!f->pad[D_ANKLE+r->lead].force&&!f->pad[D_TOE+r->lead].force)speed*=.75f;
    r->time+=speed/DROP_HZ;
    t=r->time;
    // Once both soles have come under the trunk, balance above their
    // measured midpoint. Do not pull the actor back to an ideal mark.
    if(t>2.62f){
        Vec mid=flat(mixV(f->pos[D_ANKLE],f->pos[D_ANKLE+1],.5f));
        Vec delta=mul(sub(mid,r->mark),ramp(t,2.62f,2.94f)*13.f/DROP_HZ);
        r->origin=add(r->origin,delta);
        r->mark=add(r->mark,delta);
    }
    f->stand=(Pose){r->mark,r->yaw,0};
    float brace=ramp(t,.25f,1.33f),gather=ramp(t,1.27f,2.58f),up=ramp(t,2.45f,3.68f);
    f->phase=t<.57f?RISE_REACH:t<1.44f?RISE_PUSH:t<2.45f?RISE_PLANT:up<1?RISE_EXTEND:RISE_BALANCE;
    f->guard=.16f+.64f*ramp(t,0,.67f)-.80f*up;
    f->guard=clamp(f->guard,0,1);
    const DropSample *start=&r->start;
    float lift=back?.142f:wall?.46f:.37f;
    float forward=back?0:wall?-.18f:-.175f;
    float drift=.045f*(r->lead?1.f:-1.f)*sine(PI*gather);
    Vec centre=mixV(start->pos[0],start->pos[1],.5f);
    centre=mixV(centre,here(r,0,forward*h,lift*h),brace);
    centre=mixV(centre,here(r,0,r->distance-.149f*h,.505f*h),gather);
    centre=add(centre,mul(r->right,drift*w));
    centre=mixV(centre,here(r,-.009f,r->distance,.961f*h),up);
    Vec z=vec(0,0,1);
    Vec tilt=unit(add(mul(r->front,back?-.24f:wall?.36f:1.f),mul(z,back||wall?1.f:.32f)));
    Vec axis=unit(mixV(start->torso.up,tilt,brace));
    axis=unit(mixV(axis,add(mul(r->front,.65f),mul(z,.76f)),gather));
    axis=unit(mixV(axis,z,up));
    Vec x=unit(mixV(start->torso.right,r->right,ramp(t,0,.84f)));
    Vec y=unit(cross(axis,x));x=cross(y,axis);
    Vec shoulder=add(centre,mul(axis,.433f*h));
    Vec chest=add(centre,mul(axis,.317f*h));
    r->goal[D_CHEST]=add(chest,mul(y,.064f*w));
    r->goal[D_BACK]=sub(chest,mul(y,.066f*w));
    Vec neck=unit(add(axis,mul(y,.19f*(1-up)*(back?1.f:-1.f))));
    r->goal[D_HEAD]=add(shoulder,add(mul(neck,.272f*h),mul(y,.015f*w)));
    for(int k=0;k<2;k++){
        float sign=k?1.f:-1.f;
        r->goal[D_HIP+k]=add(centre,mul(x,.082f*w*sign));
        r->goal[D_SHOULDER+k]=add(shoulder,mul(x,.174f*w*sign));
        legs(r,s,k,t,up);
        arms(r,s,k,t,up);
    }
    r->drive=ramp(t,0,.32f);
    return TRUE;
}
