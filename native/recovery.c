#include "brace.h"

// All shoes and hand anchors are expressed in the original standing
// frame. Landing freezes a sole until the next toe-off of that foot.
typedef struct Recovery Recovery;
static float size(Vec d){return root(dot(d,d));}
static float magnitude(float d){return d<0?-d:d;}
static float smooth(float t){
    t=clamp(t,0,1);return t*t*(3-2*t);
}
static Vec limited(Vec v,float length){
    float n=size(v);
    return n>length?mul(v,length/n):v;
}
static Vec rest(const Brace *p,int foot,float yaw){
    return turn(mul(vec(.105f*p->width[0],.045f,0),foot?1.f:-1.f),yaw);
}
void solePressure(struct Sole *s,float w){
    // Nominal contact areas (cm²). The patch grows as the cushion yields.
    static const float area[]={39,26,24,22};
    const float n[]={s->heel,s->inner,s->outer,s->toes};
    for(int j=0;j<4;j++){
        float contact=area[j]*w*w*(.54f+.46f*clamp(n[j]/215,0,1));
        float kPa=10*n[j]/contact;
        s->pressure[j]=kPa;
        s->compression[j]=.0065f*kPa/(118+kPa);
    }
}
// Four unilateral plantar regions per foot. The metatarsal split also
// produces a lateral centre-of-pressure shift. Only grounded soles count.
static void pressure(Recovery *f,const Brace *p,Vec demand,float weight,float t){
    Vec span=sub(f->foot[1],f->foot[0]);
    float right=clamp(dot(sub(demand,f->foot[0]),span)/clamp(dot(span,span),.01f,2),0,1);
    if(f->active){
        float unload=smooth((t-f->lift+.082f)/.082f);
        right+=((f->side?0.f:1.f)-right)*unload;
    }else if(f->land>0){
        float gain=smooth((t-f->land)/.072f);
        right=right*gain+(f->side?0:1-gain);
    }
    // The load split already accounts for the stagger between the feet.
    // Only the remaining offset should shift pressure within the shoes.
    Vec residual=sub(demand,mixV(f->foot[0],f->foot[1],right));
    f->cop=vec(0,0,0);
    for(int k=0;k<2;k++){
        struct Sole *s=f->shoe+k;
        Vec d=turn(residual,-f->yaw[k]);
        float w=p->width[0],y=clamp(d.y/w,-.052f,.179f);
        float toes=.11f*clamp((y+.052f)/.146f,0,1)+.89f*clamp((y-.094f)/.085f,0,1);
        float heel=clamp((.094f+.085f*toes-y)/.146f,0,1-toes);
        float inside=clamp(.5f+(k?-1:1)*d.x/(.064f*w),0,1);
        float front=clamp(1-heel-toes,0,1);
        float force=weight*(k?right:1-right);
        s->normal=force;s->heel=heel*force;s->toes=toes*force;
        s->inner=front*inside*force;s->outer=front*(1-inside)*force;
        solePressure(s,w);
        Vec offset=vec((k?-1:1)*front*(2*inside-1)*.032f,
            -.052f*heel+.094f*front+.179f*toes,0);
        s->point=add(f->foot[k],turn(mul(offset,w),f->yaw[k]));
        f->cop=add(f->cop,mul(s->point,force/weight));
    }
}
static void plantNext(Recovery *f,const Brace *p,Vec predict,float t){
    int foot=f->side;
    if(f->active){
        float u=clamp((t-f->lift)/(f->land-f->lift),0,1);
        float a=smooth(u);
        f->flight=16*u*u*(1-u)*(1-u);
        f->foot[foot]=mixV(f->start,f->goal,a);
        f->yaw[foot]=f->takeYaw+a*(f->landYaw-f->takeYaw);
        if(u<1)return;
        f->foot[foot]=f->goal;f->yaw[foot]=f->landYaw;
        f->active=0;f->next=t+.078f;f->steps++;
    }
    if(f->closing||t<f->next||t<.36f)return;
    Vec mid=mixV(f->foot[0],f->foot[1],.5f);
    float drift=size(sub(predict,mid));
    if(!f->steps){
        if(drift<.112f*p->height[0]||t>.89f)return;
        foot=predict.x>0;
    }else{
        foot=1-foot;
        float ahead=size(sub(predict,f->base));
        // Once the remaining velocity projects inside the forefoot of
        // the new stance, gather the trailing foot instead of lunging.
        float coast=size(f->speed)*root(.963f*p->height[0]/9.81f);
        if(f->steps>=3||t>1.88f||ahead<.094f||coast<.088f*p->width[0])f->closing=1;
    }
    f->side=foot;f->active=1;
    f->start=f->foot[foot];f->takeYaw=f->yaw[foot];
    f->lift=t+(f->steps?.083f:.098f);
    if(!f->closing){
        // Catch only a reachable fraction of the predicted excursion.
        // Re-evaluate the next foot from actual velocity at touchdown.
        Vec move=limited(sub(predict,f->base),.24f*p->height[0]);
        f->base=add(f->base,move);
        float sign=p->mirror?-1.f:1.f;
        f->base.x=sign*clamp(sign*f->base.x,0,p->wallId?.23f:.35f);
        f->base.y=clamp(f->base.y,-.68f,.202f);
        f->landYaw=(p->event==PARTNER_PULL?-sign:sign)*clamp(
            93*magnitude(f->base.x)+38*magnitude(f->base.y),0,42);
    }
    f->goal=add(f->base,rest(p,foot,f->landYaw));
    float length=size(sub(f->goal,f->start));
    f->land=f->lift+.216f+clamp(.27f*length,0,.123f);
}
// The hand reaches for a finite wall found while planning. Establish
// a fixed material point, then load it through a spring and dashpot.
// Friction opposes sliding and is bounded by the normal reaction.
static Vec wallReaction(Exchange *x,const Brace *p,Vec capture,float t,float dt){
    Recovery *f=&x->balance;
    f->normal=f->shear=0;
    if(!p->wallId)return vec(0,0,0);
    float sign=p->wall<0?-1.f:1.f;
    // Extend the arm only as the other actor lets go of the upper sleeve.
    float free=p->event==OFF_AXIS_HIT?.635f:.69f;
    if(!f->wallStart&&t>free&&t<.99f&&sign*capture.x>.151f*p->height[0])
        f->wallStart=t;
    if(!f->wallStart)return vec(0,0,0);
    float age=t-f->wallStart;
    float gap=sign*(p->wall-f->center.x);
    float reach=.174f*p->width[0]+.548f;
    if(!f->release&&age>.274f&&age<.55f&&gap<reach){
        f->hand=vec(p->wall,f->center.y+.08f*f->speed.y,1.235f*p->height[0]);
        f->release=t+.56f;
    }
    float leave=f->release?f->release:f->wallStart+.58f;
    f->reach=smooth(age/.274f)*(1-smooth((t-leave)/.37f));
    if(!f->release){
        f->hand=vec(p->wall,f->center.y+.08f*f->speed.y,1.235f*p->height[0]);
        return vec(0,0,0);
    }
    if(t>leave)return vec(0,0,0);
    float touch=smooth((t-f->release+.56f)/.062f)*(1-smooth((t-leave+.18f)/.18f));
    float approach=sign*f->speed.x;
    float compress=.114f+sign*f->center.x-(magnitude(p->wall)-.55f);
    f->normal=touch*clamp(193*compress+302*approach,0,180);
    f->shear=clamp(-159*f->speed.y,-.54f*f->normal,.54f*f->normal);
    Vec force=vec(-sign*f->normal,f->shear,0);
    Vec impulse=mul(cross(sub(f->hand,vec(0,0,.975f*p->height[0])),force),dt);
    applyMoment(x->body,WRIST_L+(sign>0),impulse);
    f->wallSpin=add(f->wallSpin,impulse);
    return force;
}
void recoverStep(Exchange *x,const Brace *p,float t,float dt){
    Recovery *f=&x->balance;
    BraceState *q=&x->state;
    LinkSystem *s=x->body;
    float kg=72*p->width[0]*p->width[0]*p->height[0];
    if(t==0){
        f->foot[0]=rest(p,0,0);f->foot[1]=rest(p,1,0);
    }
    float pendulum=root(.963f*p->height[0]/9.81f);
    Vec spin=mul(linkSpin(s),1/s->scale);
    Vec capture=add(f->center,add(mul(f->speed,pendulum),vec(.008f*spin.y,-.008f*spin.x,0)));
    if(!f->fall.start){
        int steps=f->steps;
        plantNext(f,p,capture,t);
        if(!steps&&f->steps)loseFooting(x,p,t);
    }
    if(f->fall.start){fallStep(x,p,t,dt);return;}
    Vec wall=wallReaction(x,p,capture,t,dt);
    // Positive drop is down. Solve the normal force for the same moving
    // mass used by the vertical hand impulse, then integrate its motion.
    // Horizontal braking alone must never raise the resting weight.
    float landing=f->land?smooth((t-f->land+.048f)/.085f)*(1-smooth((t-f->land)/.20f)):0;
    float targetDip=clamp(.00019f*q->normal+.089f*size(f->speed)+.044f*landing+.018f*f->flight,0,.132f);
    float down=137*(targetDip-q->drop)-20*q->down;
    float weight=clamp(kg*(9.81f-.53f*down)-q->friction,kg*4,kg*16);
    q->down+=dt*(kg*9.81f-q->friction-weight)/(.53f*kg);
    q->drop+=dt*q->down;
    f->dip=q->drop;
    Vec demand=add(f->center,mul(f->speed,.245f));
    pressure(f,p,demand,weight,t);
    Vec sole=sub(f->center,f->cop);
    float braking=f->land>0?smooth((t-f->land)/.075f):0;
    if(f->active)braking=0;
    f->braking+=(braking-f->braking)*dt*21;
    Vec contact=add(wall,vec(x->lateral,-x->force,0));
    Vec target=f->steps||f->active?f->base:vec(0,0,0);
    // The centre of pressure bounds the inverted-pendulum reaction.
    // Landings dissipate horizontal speed; the final support pair
    // brings the hips above the new stance, never the old mark.
    float settle=f->closing||(!f->active&&!f->steps&&t>.82f)?1.f:0;
    Vec ground=add(mul(sole,5.8f),mul(f->speed,-1.8f-4.5f*f->braking-7.9f*settle-(f->steps?2.95f:0)));
    ground=add(ground,mul(sub(target,f->center),(f->steps?16.f:7.f)+49*settle));
    float maxFriction=.68f*weight/kg;
    Vec accel=add(limited(ground,maxFriction),mul(contact,1/(.76f*kg)));
    f->speed=add(f->speed,mul(accel,dt));
    f->center=add(f->center,mul(f->speed,dt));
    float speed=size(f->speed);
    float u=clamp(t-2.53f,0,.78f)/.78f;
    if(u>0){
        f->center=mixV(f->center,target,u*dt*27);
        f->speed=mul(f->speed,1-u*dt*22);
    }
    f->heading+=dt*(f->landYaw-f->heading)*(f->active?4.7f:8);
    if(t>=3.33f){f->heading=f->landYaw;f->center=target;f->speed=vec(0,0,0);}
    q->travel=f->center.y;q->velocity=f->speed.y;
    f->lean+=dt*(clamp(-1.05f*f->speed.y,-.26f,.28f)-f->lean)*10;
    q->step[0]=size(f->base);
    q->capture[0]=size(capture);
    x->swing[0]=f->side;
    x->sideShift[0]=f->center.x;
    for(int i=0;i<2;i++){
        float share=f->shoe[i].normal/weight;
        Vec offset=sub(f->shoe[i].point,f->foot[i]);
        s->plantar[i]=cross(offset,vec(0,0,f->shoe[i].normal));
        s->load[i]=share;
        float angle=clamp(3.45f*f->dip+.16f*share*speed+
            (i==f->side?.49f*f->flight:0),0,.79f);
        s->rate[i]=(angle-s->flexion[i])/(.046f+dt);
        s->flexion[i]+=dt*s->rate[i];
    }
    turnLinks(s,1-s->load[1],s->load[1],dt);
}
void recoverPose(BodyMotion *m,const Exchange *x,const Brace *p){
    const Recovery *f=&x->balance;
    const LinkSystem *s=x->body;
    if(x->state.time<=0)return;
    float settle=1-smooth((x->state.time-2.43f)/.85f);
    // Contact phase allows the shoulder belt to recoil above the hips.
    m->lean=settle*(.35f*f->lean-clamp(s->angle[THORAX].x,-.32f,.32f));
    m->center.x+=f->center.x-.18f*m->roll;
    m->center.y=f->center.y-.24f*m->lean;
    m->center.z-=f->dip*settle;
    m->twist+=f->heading*DEG;
    m->pelvis+=f->heading*DEG;
    m->bank=settle*(.21f*m->roll+.39f*s->angle[NECK].y);
    m->effort=settle*clamp(size(f->speed)+x->state.normal/302+.003f*f->normal,0,1);
    m->rightSupport=f->shoe[1].normal/clamp(f->shoe[0].normal+f->shoe[1].normal,1,5000);
    m->pressure=f->cop;
    for(int i=0;i<2;i++){
        LegPose *leg=m->leg+i;
        leg->sole=f->foot[i];leg->yaw=f->yaw[i];
        float active=smooth(x->state.time/.21f)*settle;
        const float *pad=f->shoe[i].compression;
        leg->cushion[0]=active*pad[0];leg->cushion[3]=active*pad[3];
        leg->cushion[1]=active*pad[1+i];leg->cushion[2]=active*pad[2-i];
        leg->flight=f->side==i?f->flight:0;
        leg->sole.z=.096f*leg->flight;
        leg->pitch=leg->flight*(1-2*clamp((x->state.time-f->lift)/clamp(f->land-f->lift,.1f,1),0,1))*.39f;
        m->kneeTurn[i]+=.58f*f->heading*DEG;
    }
    if(f->fall.start)fallPose(m,x);
    if(x->state.time>=3.399f){
        for(int i=0;i<2;i++){m->leg[i].sole=rest(p,i,0);m->leg[i].yaw=0;m->kneeTurn[i]=0;}
        m->center.x=-.009f;m->center.y=0;m->pelvis=m->twist=0;
        m->neckYaw=0;
    }
}
Pose recoveredMark(Pose mark,const Brace *pair){
    if(!pair->level)return mark;
    const Recovery *f=&exchangeAt(pair,3.4f)->balance;
    mark.position=add(mark.position,turn(f->base,mark.angle));
    mark.angle+=f->landYaw;
    if(mark.angle>360)mark.angle-=360;
    if(mark.angle<0)mark.angle+=360;
    return mark;
}

BOOL recoveryTests(void){
    WCHAR msg[176];
    for(int event=PARTNER_PUSH;event<=OFF_AXIS_HIT;event++){
        float weak=0;
        int medium=0;
        for(int level=1;level<=4;level++){
            Brace p={{1,.95f},{1,.91f},1,0,event,minI(level,3)==3, minI(level,3)};
            if(level==4){p.wallId=3;p.wall=-.69f;}
            Vec previous[2]={0};
            int held[2]={0},steps=0;
            float tension=0,wall=0,angle=0,vertical=0,lever=0,caught=0;
            Vec hand={0};
            for(int i=1;i<=816;i++){
                const Exchange *x=exchangeAt(&p,i/240.f);
                const Recovery *f=&x->balance;
                if(x->defect>.0001f||f->steps<steps||f->steps>steps+1)return FALSE;
                steps=f->steps;
                if(steps==1&&!f->active)caught=size(f->speed);
                float weight=0;
                for(int j=0;j<2;j++){
                    const struct Sole *foot=f->shoe+j;
                    if(foot->heel<0||foot->inner<0||foot->outer<0||foot->toes<0||
                       magnitude(foot->normal-foot->heel-foot->inner-foot->outer-foot->toes)>.001f)return FALSE;
                    weight+=foot->normal;
                    for(int pad=0;pad<4;pad++)
                        if(!(foot->pressure[pad]>=0&&foot->compression[pad]<.0065f)||
                            (!foot->normal&&foot->compression[pad]))return FALSE;
                    int flying=j==f->side&&f->flight>0;
                    float moment=size(x->body->plantar[j]);
                    if(flying&&(foot->normal||size(x->body->ankle[j])||moment))return FALSE;
                    if(moment>lever)lever=moment;
                    if(!flying&&held[j]&&size(sub(f->foot[j],previous[j]))>.00001f)return FALSE;
                    previous[j]=f->foot[j];held[j]=!flying;
                    float force=x->body->muscle[TIBIA_L+j].path[0].tension;
                    if(force>tension)tension=force;
                }
                if(!(weight>=287.99f&&weight<=1152.01f)||magnitude(f->shear)>.54f*f->normal+.001f)return FALSE;
                vertical+=(72*9.81f-x->state.friction-weight)/240;
                if(magnitude(vertical-.53f*72*x->state.down)>.002f)return FALSE;
                if(i==816&&(magnitude(weight-72*9.81f)>.15f||lever<1))return FALSE;
                if(f->normal>0){
                    if(f->reach!=1||f->hand.x!=p.wall||(wall&&size(sub(hand,f->hand))>0))return FALSE;
                    hand=f->hand;
                    if(f->normal>wall)wall=f->normal;
                }
                angle=f->heading;
                if(i==816&&(f->active||f->reach||size(f->speed)||
                    (steps&&!f->closing)||size(sub(f->center,f->base))>.00001f))return FALSE;
            }
            if(level==1){if(steps)return FALSE;weak=tension;}
            if(level==2)medium=steps;
            if(level==3&&steps<=medium)return FALSE;
            if(level>=3&&(steps<2||magnitude(angle)<5||tension<=weak))return FALSE;
            if((level==4)!=(wall>0))return FALSE;
            wsprintfW(msg,L"Recovery event %d level %d steps %d knee %d N wall %d N turn %d.%d deg after catch %d mm/s\r\n",
                event,level,steps,(int)tension,(int)wall,(int)angle,(int)(10*magnitude(angle))%10,(int)(caught*1000));
            logLine(msg);
        }
    }
    return TRUE;
}
