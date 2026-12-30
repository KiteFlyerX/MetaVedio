#include "contact.h"
#include "forward.h"
#include "walk.h"
#include "life.h"
#include "tumble.h"
#include "solid.h"
#include "skid.h"
#include "ui.h"
#include "drama.h"
#include "motion.h"
#include "shoulder.h"
#include "grip.h"
#include "soft.h"
#include "haul.h"
#include "cargo.h"
#include "rigid.h"
#include "flight.h"
#include "slip.h"
#include "team.h"
#include "brace.h"
#include "anatomy.h"
#include "fit.h"
#include "oral.h"
BOOL haulFilm(Surface *s);
BOOL slipFilm(Surface *s);
BOOL teamFilm(Surface *s,BOOL stills);
BOOL braceFilm(Surface *s,BOOL stills);
BOOL skidFilm(Surface *s,BOOL stills);
BOOL tandemFilm(Surface *s,BOOL stills);
BOOL contactFilm(Surface *s,BOOL stills);
BOOL balanceFilm(Surface *s,BOOL stills);
BOOL torqueFilm(Surface *s,BOOL stills);
BOOL muscleFilm(Surface *s,BOOL stills);
BOOL recoveryFilm(Surface *s,BOOL stills);
BOOL fallFilm(Surface *s,BOOL stills);
BOOL tumbleFilm(Surface *s,BOOL stills,BOOL rise);
BOOL loadTests(void);
int loadMovies(Surface *s);
int reachTest(void);
#define CHECK(test) do{if(!(test)){logLine(L"FAILED " #test L"\r\n");return 1;}}while(0)
static Project p,copy;
static Surface s;
static Movie movie;

// Fixed model replies exercise the actual data path offline, without credentials.
static const WCHAR *const sceneReplies[]={
    L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"approach\\\",\\\"target\\\":3,\\\"line\\\":\\\"那阵船笛，还是老渡船？\\\",\\\"memory\\\":\\\"她也许还留着船钥匙。\\\"}\"}}]}",
    L"{\"id\":\"fake\",\"choices\":[{\"message\":{\"content\":\"{\\\"target\\\":2,\\\"action\\\":\\\"greet\\\",\\\"line\\\":\\\"哥？你还听得出来！\\\",\\\"memory\\\":\\\"他认出了船笛。\\\"}\"}}],\"usage\":{\"tokens\":17}}",
    L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"face\\\",\\\"target\\\":3,\\\"line\\\":\\\"左边那只汽笛，还漏气呢。\\\",\\\"memory\\\":\\\"林夏认出了我。\\\"}\"}}]}",
    L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"wait\\\",\\\"target\\\":0,\\\"line\\\":\\\"那就留下修好它。钥匙给你。\\\",\\\"memory\\\":\\\"终于能把钥匙还给哥哥了。\\\"}\"}}]}"
};
static BOOL contains(const WCHAR *str,const WCHAR *part){
    for(;*str;str++){
        int i=0;
        while(part[i]&&str[i]==part[i])i++;
        if(!part[i])return TRUE;
    }
    return FALSE;
}
static BOOL nearPoint(Vec a,Vec b,float radius){
    Vec d=sub(a,b);return dot(d,d)<=radius*radius;
}
static int haulContacts(int height,int build,int fps,int kg){
    static StudyPose study;
    setup(&p,0);
    p.fps=fps;insertObject(&p,ACTOR,vec(-1,0,0));
    p.profiles[0].shape.height=height;p.profiles[0].shape.build=build;
    CHECK(addCarrySet(&p,0,0));
    Object *box=&p.obj[3];box->base.pose=(float)kg;
    p.obj[insertObject(&p,COLUMN,vec(0,.28f,0))].size=vec(.32f,.32f,1.18f);
    CHECK(planHaul(&p,0,0,box->id,0,NULL)&&validProject(&p));
    Beat *b=p.drama.beats;Route *r=p.routes;
    BOOL overload=kg>r->carry.capacity;
    CHECK(overload?!r->count:r->count>0);
    Rig rig={0};
    rig.cs=1;rig.shape=&p.profiles[0].shape;rig.action=b;rig.route=r;
    int raised=0,braked=0,steps[2]={0},peak=0;
    float low=1000,high=0;
    Vec lastFoot[2]={{0}};BOOL held[2]={0};
    for(int f=0;f<=b->last;f++){
        Pose rootPose=stagePose(&p,p.obj,f,NULL);
        Vec pos=stagePose(&p,box,f,NULL).position;
        rig.expression=expressionAt(&p,0,f,rootPose,b);
        capturePose(&rig,p.obj,rootPose,f,fps,&study);
        const LoadPose *load=&study.motion.load;
        CHECK(load->kind==LIFT_CRATE&&nearPoint(pos,add(rootPose.position,load->prop),.0001f));
        CHECK(pos.z>=.8f&&pos.z<=1.02f);
        CHECK(!overload||nearPoint(pos,box->base.position,.00001f));
        CHECK(load->grip>.999f||(!load->force&&pos.z==.8f));
        if(pos.z>1)raised++;
        if(load->reaction.x>.1f*kg)braked++;
        if(f>3*fps&&f<b->last-3*fps){
            if(load->force>high)high=load->force;
            if(load->force<low)low=load->force;
        }
        peak=maxI(peak,(int)load->force);
        for(int j=0;j<2;j++){
            ArmJoints a=study.arm[j];
            Vec target=loadWrist(load,j?1:-1);
            if(load->reach>=.99999f&&!nearPoint(a.wrist,target,.0002f)){
                WCHAR msg[144];Vec delta=sub(a.wrist,target);
                wsprintfW(msg,L"Haul wrist: height %d build %d mass %d frame %d side %d error %d um\r\n",
                    height,build,kg,f,j,(int)(1000000*root(dot(delta,delta))));
                logLine(msg);return 1;
            }
            LegPose leg=study.motion.leg[j];
            Vec foot=add(rootPose.position,leg.sole);
            if(leg.flight==0&&held[j])CHECK(nearPoint(foot,lastFoot[j],.0002f));
            if(held[j]&&leg.flight>0)steps[j]++;
            held[j]=leg.flight==0;lastFoot[j]=foot;
        }
        CHECK(held[0]||held[1]);
    }
    CHECK(peak>0);
    if(overload)CHECK(!raised&&!steps[0]&&!steps[1]&&peak<kg*9.81f);
    else{
        CHECK(raised&&braked);
        CHECK(low<9.6f*kg&&high>10.f*kg);
        CHECK(focusYaw(&p,0,b->last/2,stagePose(&p,p.obj,b->last/2,NULL))<-.12f);
        CHECK(steps[0]==haulSteps(b,r)&&steps[0]==steps[1]);
    }
    return 0;
}
static int checkSlip(int kg,int fps,float angle,BOOL drop){
    setup(&p,0);p.fps=fps;
    insertObject(&p,ACTOR,vec(-1,0,0));p.obj[0].appearance=0;p.obj[0].base.angle=angle;
    CHECK(addCarrySet(&p,0,0));
    Object *box=p.obj+3;
    box->base.pose=(float)kg;box->appearance=1;
    WCHAR error[180]={0};
    if(!planHaul(&p,0,0,0,0,error)){
        logLine(error);logLine(L"\r\n");return 1;
    }
    CHECK(validProject(&p));
    Beat *b=p.drama.beats;Route *r=p.routes;
    CHECK(drop==dropped(r)&&r->cushion>0);
    int falls=0,turned=0,stumbles=0;float peak=0;
    Vec previous[2]={{0}},last={0};BOOL planted[2]={0};
    for(int f=0;f<p.frames;f++){
        Pose a=stagePose(&p,p.obj,f,NULL);
        Vec pos=stagePose(&p,box,f,NULL).position;
        float tilt=crateTilt(&p,box->id,f);
        BodyMotion m=bodyMotion(p.obj,a,b,r,f,fps,1,1,0,0);
        const LoadPose *q=&m.load;
        float freeTime=looseAge(r,q->phase);
        if(tilt>.025f)turned++;
        if(tilt>peak)peak=tilt;
        if(freeTime>=0){
            BodyState state=tumble(r,freeTime);
            CHECK(bottomGap(r,&state)>=-.0001f&&!q->force);
            if(state.velocity.z< -1)falls++;
            if(m.leg[0].flight||m.leg[1].flight)stumbles++;
        }else CHECK(nearPoint(pos,add(a.position,turn(q->prop,a.angle)),.0001f));
        if(f)CHECK(nearPoint(pos,last,.24f));
        last=pos;
        for(int k=0;k<2;k++){
            const LegPose *leg=m.leg+k;
            Vec foot=add(a.position,turn(leg->sole,a.angle));
            if(!leg->flight&&planted[k])CHECK(nearPoint(foot,previous[k],.0002f));
            planted[k]=leg->flight==0;previous[k]=foot;
        }
        CHECK(planted[0]||planted[1]);
    }
    CHECK(turned&&peak>.03f);
    if(drop){
        CHECK(falls>2&&stumbles>5&&last.z<.0001f);
        Vec rootPosition=stagePose(&p,p.obj,p.frames,NULL).position;
        CHECK(nearPoint(rootPosition,add(haulPath(b,r,.5f).position,turn(vec(0,-.38f,0),angle)),.0001f));
        CHECK(!benchOccupied(&p,p.obj[1].base.position,p.frames)&&!benchOccupied(&p,p.obj[2].base.position,p.frames));
        copy=p;insertObject(&copy,BOX,rootPosition);CHECK(!validProject(&copy));
    }else CHECK(!falls&&!stumbles&&nearPoint(last,add(p.obj[2].base.position,vec(0,0,.8f)),.0001f));
    CHECK(continueShot(&p,&copy)&&nearPoint(copy.obj[3].base.position,last,.0001f));
    if(drop)CHECK(contains(copy.prior[0].notes,L"失手"));
    copy=p;copy.routes[0].cushion=0;CHECK(!validProject(&copy));
    copy=p;copy.obj[3].appearance=0;CHECK(!validProject(&copy));
    return 0;
}
static int checkSpotRequest(void){
    static Observation view;
    static WCHAR request[REQUEST_CHARS];
    setup(&p,0);insertObject(&p,ACTOR,vec(-1,0,0));p.obj[0].appearance=0;
    CHECK(addCarrySet(&p,0,0));p.obj[3].base.pose=20;
    insertObject(&p,ACTOR,vec(0,-.94f,0));
    insertObject(&p,ACTOR,vec(2,-1.4f,0));
    Decision ask,help,refuse,wait={0};
    CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"ask_spot\\\",\\\"target\\\":4,\\\"next\\\":5,\\\"line\\\":\\\"帮我看着点。\\\",\\\"memory\\\":\\\"不想承认我会怕\\\"}\"}}]}",&ask));
    CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"spot\\\",\\\"target\\\":1,\\\"line\\\":\\\"我在后面。\\\",\\\"memory\\\":\\\"别让他看出我紧张\\\"}\"}}]}",&help));
    CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"stand_clear\\\",\\\"target\\\":1,\\\"line\\\":\\\"我不碰你。\\\",\\\"memory\\\":\\\"不敢靠近\\\"}\"}}]}",&refuse));
    observeScene(&p,4,0,&view);CHECK(!planBeat(&p,&view,&help));
    observeScene(&p,0,0,&view);
    CHECK(makeRequest(&p,&view,L"test",request)&&contains(request,L"\\\"spotter_id\\\":5"));
    CHECK(planBeat(&p,&view,&ask)&&validProject(&p));
    int frame=p.drama.beats[0].last+1;
    observeScene(&p,5,frame,&view);CHECK(!planBeat(&p,&view,&help));
    observeScene(&p,4,frame,&view);
    CHECK(makeRequest(&p,&view,L"test",request)&&contains(request,L"\\\"asks_to_spot\\\":true")&&
        !contains(request,L"不想承认我会怕"));
    copy=p;CHECK(planBeat(&copy,&view,&wait));
    observeScene(&copy,4,copy.drama.beats[1].last+1,&view);
    CHECK(!planBeat(&copy,&view,&help)&&copy.drama.count==2);
    copy=p;observeScene(&copy,4,frame,&view);
    CHECK(planBeat(&copy,&view,&refuse)&&validProject(&copy)&&dropped(copy.routes+2));
    observeScene(&copy,0,copy.frames,&view);
    CHECK(makeRequest(&copy,&view,L"test",request)&&contains(request,L"\\\"bench_brace\\\":true")&&
          contains(request,L"\\\"steadied_by\\\":0")&&!contains(request,L"不敢靠近"));
    observeScene(&p,4,frame,&view);
    CHECK(planBeat(&p,&view,&help)&&validProject(&p)&&p.drama.count==3&&!dropped(p.routes+2));
    observeScene(&p,0,p.frames,&view);
    CHECK(makeRequest(&p,&view,L"test",request)&&contains(request,L"\\\"steadied_by\\\":5")&&
          contains(request,L"\\\"foot_slip\\\":true")&&!contains(request,L"别让他看出我紧张"));
    CHECK(continueShot(&p,&copy)&&contains(copy.prior[4].notes,L"别让他看出我紧张")&&
        !contains(copy.prior[0].notes,L"别让他看出我紧张")&&contains(copy.prior[0].notes,L"同伴接住上臂"));
    logLine(L"Skid invitation, response, expiry, observed outcome and private memory PASS\r\n");
    return 0;
}
static int checkBalanceSignal(void){
    static Observation view;
    static WCHAR request[REQUEST_CHARS];
    setup(&p,0);
    insertObject(&p,ACTOR,vec(0,0,0));
    insertObject(&p,ACTOR,vec(0,1.4f,0));
    insertObject(&p,ACTOR,vec(1,1.3f,0));
    p.obj[0].base.angle=0;p.obj[1].base.angle=p.obj[2].base.angle=180;
    Decision signal,help,decline={0};
    CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"unsteady\\\",\\\"target\\\":2,\\\"next\\\":2,\\\"line\\\":\\\"扶我一下。\\\",\\\"memory\\\":\\\"刚才有点害怕\\\"}\"}}]}",&signal));
    CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"steady\\\",\\\"target\\\":1,\\\"line\\\":\\\"慢点。\\\",\\\"memory\\\":\\\"担心他没休息好\\\"}\"}}]}",&help));
    observeScene(&p,1,0,&view);
    CHECK(!planBeat(&p,&view,&help));
    observeScene(&p,0,0,&view);
    CHECK(planBeat(&p,&view,&signal)&&validProject(&p));
    int frame=p.drama.beats[0].last+1;
    observeScene(&p,2,frame,&view);
    CHECK(!planBeat(&p,&view,&help));
    copy=p;copy.obj[1].base.angle=0;
    observeScene(&copy,1,frame,&view);
    CHECK(!planBeat(&copy,&view,&help));
    insertObject(&copy,BOX,vec(0,.71f,0));
    copy.obj[1].base.angle=180;copy.obj[3].size.z=3;
    observeScene(&copy,1,frame,&view);
    CHECK(!planBeat(&copy,&view,&help));
    observeScene(&p,1,frame,&view);
    CHECK(makeRequest(&p,&view,L"test",request)&&contains(request,L"\\\"asks_for_support\\\":true"));
    CHECK(!contains(request,L"刚才有点害怕"));
    copy=p;CHECK(planBeat(&copy,&view,&decline)&&copy.drama.count==2);
    observeScene(&copy,1,copy.drama.beats[1].last+1,&view);
    CHECK(!planBeat(&copy,&view,&help));
    observeScene(&p,1,frame,&view);
    CHECK(planBeat(&p,&view,&help)&&p.drama.count==4&&validProject(&p));
    CHECK(p.drama.beats[2].actor==2&&p.drama.beats[3].actor==1&&p.drama.beats[3].target==2);
    observeScene(&p,0,p.frames,&view);
    CHECK(makeRequest(&p,&view,L"test",request)&&contains(request,L"\\\"steadied_by\\\":2")&&
        !contains(request,L"担心他没休息好"));
    CHECK(continueShot(&p,&copy)&&contains(copy.prior[1].notes,L"担心他没休息好")&&
        !contains(copy.prior[0].notes,L"担心他没休息好"));
    logLine(L"Brace request, visibility, refusal, contact and private memory PASS\r\n");
    return 0;
}
static int checkSkid(int fps,float yaw,BOOL assist,BOOL wet,float range,int h0,int h1){
    static StudyPose pose[2];
    setup(&p,0);p.fps=fps;
    insertObject(&p,ACTOR,turn(vec(-1,0,0),yaw));
    p.obj[0].appearance=0;p.obj[0].base.angle=yaw;p.profiles[0].shape.height=h0;
    CHECK(addCarrySet(&p,0,0));
    Object *box=p.obj+3;box->base.pose=(float)(int)(20*h0/180.f+.5f);box->appearance=wet;
    int k=insertObject(&p,ACTOR,turn(vec(0,-range,0),yaw));
    p.obj[k].base.angle=yaw;p.obj[k].appearance=1;p.profiles[k].shape.height=h1;
    WCHAR msg[224]={0};
    if(!planSkid(&p,0,0,box->id,0,assist,msg)){logLine(msg);return 1;}
    Beat *b=p.drama.beats;Route *r=p.routes;
    BOOL caught=assist&&range<=1.11f;
    CHECK(validProject(&p)&&skidding(r)&&skidPeer(b,r,p.obj[k].id));
    CHECK(dropped(r)==(!caught||wet));
    int contact=0,bench=0,skate=0;
    float miss=0,top=0,grip=0;
    for(int f=b->first;f<=b->last;f++){
        float phase=beatPhase(b,f),t=skidTime(r,phase);
        Skid q=skidAt(r,t);
        Pose a=stagePose(&p,box,f,NULL);
        if(t<-.05f||t>3.85f)continue;
        Pose marks[2];
        for(int n=0;n<2;n++){
            int id=n?k:0;
            Object body;
            marks[n]=stagePose(&p,p.obj+id,f,&body);
            Rig rig={.cs=1,.shape=&p.profiles[id].shape};
            actorCues(&rig,&p,id,&body,marks[n],f);
            capturePose(&rig,&body,marks[n],f,fps,pose+n);
            const LegPose *leg=pose[n].motion.leg;
            CHECK(leg->flight==0||leg[1].flight==0);
        }
        const LoadPose *load=&pose[0].motion.load;
        if(q.slide>0)skate++;
        if(!q.release){
            CHECK(nearPoint(a.position,add(marks[0].position,turn(load->prop,yaw)),.0001f));
            for(int h=0;h<2;h++){
                Vec err=sub(pose[0].arm[h].wrist,loadWrist(load,h?1:-1));
                float d=root(dot(err,err));if(d>grip)grip=d;
            }
        }else{
            CHECK(!load->force&&flightGap(&q.box)>=-.00002f);
            if(flightGap(&q.box)<.10f){
                float rear=flightRear(&q.box);
                if(rear<=pose[0].motion.leg[1].sole.y+.201f){
                    wsprintfW(msg,L"Skid clearance at %d: rear %d mm shoe %d mm\r\n",f,(int)(1000*rear),
                        (int)(1000*(pose[0].motion.leg[1].sole.y+.201f)));logLine(msg);
                }
                CHECK(rear>pose[0].motion.leg[1].sole.y+.201f);
            }
            CHECK(nearPoint(a.position,turn(sub(q.box.center,mul(q.box.z,.1225f)),yaw),.0001f));
        }
        if(q.arm.normal){
            contact++;
            for(int h=0;h<2;h++){
                ContactPatch *x=pose[0].patch+h,*y=pose[1].patch+h;
                Vec shift=turn(sub(marks[0].position,marks[1].position),-yaw);
                Vec err=sub(add(shift,x->point),y->point);
                float d=root(dot(err,err));if(d>miss)miss=d;
                for(int i=0;i<4;i++)for(int j=0;j<3;j++){
                    err=sub(add(shift,x->pads[i][j]),y->pads[i][j]);
                    d=root(dot(err,err));if(d>miss)miss=d;
                }
            }
        }
        if(q.benchForce){
            bench++;
            Vec err=sub(pose[0].patch[0].point,vec(-.608f,.39f,.8f));
            float d=root(dot(err,err));if(d>top)top=d;
        }
    }
    wsprintfW(msg,L"Skid %d/%d %d fps, catch %d, bench %d, misses in um: palms %d bench %d grips %d\r\n",
        h0,h1,fps,contact,bench,(int)(miss*1e6f),(int)(top*1e6f),(int)(grip*1e6f));
    logLine(msg);
    CHECK(skate>3&&(contact>0)==caught&&(bench>0)==!caught);
    CHECK(miss<.0005f&&top<.0005f&&grip<.0005f);
    Pose end=placedCargo(&p,box,b->last);
    CHECK(nearPoint(end.position,placedCargo(&p,box,b->last+1).position,.00001f));
    CHECK(dropped(r)?end.position.z<.001f:end.position.z==.80f);
    if(dropped(r)){
        copy=p;
        wsprintfW(msg,L"Skid landed yaw change %d millidegrees, y %d mm\r\n",
            (int)((end.angle-yaw)*1000),(int)(turn(end.position,-yaw).y*1000));logLine(msg);
        CHECK(planTeam(&copy,0,p.obj[k].id,box->id,b->last+1,FALSE,msg)&&validProject(&copy));
        const Beat *pair=copy.drama.beats+3;
        TeamLift *team=&copy.routes[3].team;
        CHECK(pair->action==TEAM_LIFT&&team->alignment>2&&team->alignment<5);
        Vec planted[2][2]={0};BOOL fixed[2][2]={0};
        for(int f=pair->first;f<=pair->last;f++){
            Pose now=stagePose(&copy,copy.obj+3,f,NULL);
            if(f==pair->first)CHECK(nearPoint(now.position,end.position,.00001f)&&now.angle==end.angle);
            if(f==pair->last)CHECK(now.angle==yaw&&now.position.z==.80f);
            for(int a=0;a<2;a++){
                int index=a?k:0;Object body;
                Pose mark=stagePose(&copy,copy.obj+index,f,&body);
                Rig rig={.cs=1,.shape=&copy.profiles[index].shape};
                actorCues(&rig,&copy,index,&body,mark,f);
                capturePose(&rig,&body,mark,f,fps,pose+a);
                const BodyMotion *m=&pose[a].motion;
                CHECK(nearPoint(add(mark.position,turn(m->load.prop,mark.angle)),now.position,.0002f));
                for(int h=0;h<2;h++){
                    if(m->load.reach==1)CHECK(nearPoint(pose[a].arm[h].wrist,loadWrist(&m->load,h?1:-1),.0005f));
                    Vec sole=add(mark.position,turn(m->leg[h].sole,mark.angle));
                    if(fixed[a][h]&&!m->leg[h].flight)CHECK(nearPoint(sole,planted[a][h],.0002f));
                    planted[a][h]=sole;fixed[a][h]=!m->leg[h].flight;
                }
            }
        }
        team->alignment+=1;
        CHECK(!validProject(&copy));
    }
    copy=p;copy.routes[0].carry.skid.release+=.05f;CHECK(!validProject(&copy));
    copy=p;copy.obj[k].base.position.x+=.15f;CHECK(!validProject(&copy));
    copy=p;copy.routes[0].carry.skid.peer=b->actor;CHECK(!validProject(&copy));
    copy=p;copy.routes[0].cushion=dropped(r)?3.f:4.f;CHECK(!validProject(&copy));
    copy=p;clearBeats(&copy);
    copy.obj[insertObject(&copy,BOX,turn(vec(0,.52f,0),yaw))].size=vec(.10f,.10f,.23f);
    U32 before=digest(&copy,sizeof copy);
    CHECK(!planSkid(&copy,0,0,0,0,FALSE,NULL)&&before==digest(&copy,sizeof copy));
    return 0;
}
static float separation(Vec a,Vec b){
    Vec d=sub(a,b);return root(dot(d,d));
}
static int checkBalanceTrack(int fps,int direction,int height,int build){
    static StudyPose pose;
    static Object actor;
    setup(&p,0);p.fps=fps;
    CHECK(insertObject(&p,ACTOR,vec(.27f,-.38f,0))==0);
    p.obj->base.angle=direction*49.f;
    Shape *shape=&p.profiles[0].shape;
    shape->height=height;shape->build=build;
    int ground=insertObject(&p,GROUND,vec(0,0,0));
    p.obj[ground].appearance=1;
    U32 original=digest(&p,sizeof p);
    CHECK(!planBalance(&p,0,2,direction,3)&&original==digest(&p,sizeof p));
    p.obj[ground].appearance=0;
    CHECK(planBalance(&p,0,2,direction,3)&&validProject(&p));
    const Beat *b=p.drama.beats;
    CHECK(b->action==STEADY_SELF&&b->last-b->first==fps*BALANCE_SECONDS);
    copy=p;copy.routes[0].drop.direction=4;CHECK(!validProject(&copy));
    copy=p;copy.routes[0].drop.rise=1;CHECK(!validProject(&copy));
    copy=p;copy.drama.beats[0].to.position.x+=.01f;CHECK(!validProject(&copy));
    copy=p;insertObject(&copy,BOX,b->to.position);CHECK(!validProject(&copy));
    float w=.96f*(shape->build*.01f),h=height/180.f;
    int single=0;
    Vec next[2]={0};
    U32 stamp=digest(&p,sizeof p);
    for(int j=b->last;j>=b->first;j--){
        Pose mark=stagePose(&p,p.obj,j,&actor);
        Rig r={.cs=1,.shape=shape};
        authoredCues(&r,&p,0,&actor,mark,j);
        capturePose(&r,&actor,mark,j,fps,&pose);
        const BalanceFrame *a=balanceAt(b,p.routes,j,fps,w,h);
        CHECK(pose.hasField&&pose.motion.driven&&r.action==b);
        CHECK(digest(&a->field,sizeof a->field)==digest(&pose.field,sizeof pose.field));
        for(int k=0;k<2;k++){
            const LegPose *leg=pose.motion.leg+k;
            Vec sole=add(mark.position,turn(leg->sole,mark.angle));
            CHECK(nearPoint(sole,add(b->from.position,turn(a->foot[k],b->from.angle)),.00002f));
            if(j<b->last)CHECK(separation(sole,next[k])<.147f);
            next[k]=sole;
            Vec thigh=sub(leg->hip,leg->knee),shin=sub(leg->knee,leg->ankle);
            thigh.z/=h;shin.z/=h;
            CHECK(nearPoint(vec(root(dot(thigh,thigh)),root(dot(shin,shin)),0),vec(.455f,.455f,0),.0002f));
            if(leg->flight>0){single++;CHECK(!leg->reaction);}
        }
    }
    CHECK(single>5&&stamp==digest(&p,sizeof p));
    CHECK(planBalance(&p,0,b->last+1,direction,1)&&validProject(&p));
    CHECK(nearPoint(p.drama.beats[1].from.position,b->to.position,.00001f));
    return 0;
}
static int checkIntent(int which){
    setup(&p,0);
    p.fps=which==5?25:which==6?30:24;
    Vec start=vec(0,0,0),end=vec(0,3.4f,0);
    int actor=insertObject(&p,ACTOR,start);
    p.obj[actor].appearance=0;
    if(which==1||which==4){
        int box=insertObject(&p,BOX,vec(0,1.65f,0));
        p.obj[box].size=vec(.55f,.45f,1.20f);
    }
    if(which==2||which==4){
        int tile=insertObject(&p,GROUND,vec(0,which==4?3.f:1.55f,0));
        p.obj[tile].size=vec(4,.82f,1);p.obj[tile].appearance=1;
    }
    if(which==3||which==4){
        int step=insertObject(&p,BOX,vec(0,which==4?.77f:1.64f,0));
        p.obj[step].size=vec(3,.91f,.12f);
    }
    if(which==5)end=vec(2.7f,-1.5f,0);
    if(which==6){
        p.profiles[0].shape.height=165;p.profiles[0].shape.build=92;
        p.obj[0].base.angle=64;
        end=turn(vec(0,2.6f,0),64);
    }
    WCHAR msg[148];wsprintfW(msg,L"Intent case %d\r\n",which);logLine(msg);
    if(!planWalk(&p,actor,0,end,0)){
        logLine(L"Intent plan FAILED\r\n");
        return 1;
    }
    const Beat *b=p.drama.beats;
    const WalkPlan *route=&p.routes[0].walk;
    int wet=0,high=0,offset=0;
    for(int k=0;k<route->count;k++){
        Landing g=route->goal[k];
        if(g.surface&WET_SHOE)wet++;
        if(g.z>0)high++;
        offset=maxI(offset,maxI(g.x,-g.x));
    }
    wsprintfW(msg,L"Intent %d: %d frames, %d landings, %d on wet, %d raised, lateral extent %d mm\r\n",
        which,b->last+1,route->count,wet,high,offset);logLine(msg);
    CHECK(validProject(&p)&&nearPoint(b->to.position,end,.001f));
    CHECK(which!=0||b->last<6*p.fps);
    CHECK((which!=1&&which!=4)||offset>730);
    CHECK((which!=2&&which!=4)||(wet>=2&&b->last>7*p.fps));
    CHECK((which!=3&&which!=4)||high>=2);
    copy=p;copy.routes->walk.lead=2;CHECK(!validProject(&copy));
    copy=p;copy.routes->walk.count=0;CHECK(!validProject(&copy));
    copy=p;copy.routes->walk.goal[0].z+=35;CHECK(!validProject(&copy));
    copy=p;copy.drama.beats->to.position.x+=.05f;CHECK(!validProject(&copy));
    copy=p;copy.profiles[actor].shape.height=152;CHECK(!validProject(&copy));
    copy=p;
    int wall=insertObject(&copy,BOX,end);
    copy.obj[wall].size=vec(1,.5f,2);CHECK(!validProject(&copy));
    Vec prev[2]={0};int fixed[2]={0};
    static Object body;
    static StudyPose study;
    int planted=0,looksDown=0,looksAhead=0;
    for(int frame=b->last;frame>=0;frame--){
        Pose rootPose=stagePose(&p,p.obj+actor,frame,&body);
        const WalkFrame *sample=walkAt(route,frame);
        if(sample->watchGround>.32f)looksDown++;
        if(sample->lookTurn*sample->lookTurn>.0064f)looksAhead++;
        if(!frame||frame==b->last)CHECK(sample->watchGround==0&&sample->lookTurn==0);
        Rig rig={.cs=1,.shape=&p.profiles[actor].shape};
        authoredCues(&rig,&p,actor,&body,rootPose,frame);
        capturePose(&rig,&body,rootPose,frame,p.fps,&study);
        CHECK(study.motion.driven&&study.hasField&&rig.action==b);
        CHECK(digest(&sample->body.field,sizeof study.field)==digest(&study.field,sizeof study.field));
        for(int k=0;k<2;k++){
            LegPose leg=study.motion.leg[k];
            Vec actual=add(rootPose.position,turn(leg.sole,rootPose.angle));
            Vec expected=add(start,turn(sample->body.foot[k],b->from.angle));
            // Recover the support mark from the visible moving shoe.
            float yaw=rootPose.angle+leg.yaw;
            float edge=leg.pitch>0?-.069f:.201f;
            Vec contact=add(actual,turn(vec(0,edge*study.width*cosine(leg.pitch),
                edge*study.width*study.height*sine(leg.pitch)),yaw));
            Vec mark=sub(contact,turn(vec(0,edge*study.width,0),yaw));
            CHECK(nearPoint(mark,expected,.00008f));
            if(fixed[k]&&leg.reaction>0){
                CHECK(nearPoint(prev[k],mark,.00008f));planted++;
            }
            Vec hip=sub(leg.hip,leg.knee),ankle=sub(leg.ankle,leg.knee);
            hip.z/=study.height;ankle.z/=study.height;
            CHECK(nearPoint(vec(root(dot(hip,hip)),root(dot(ankle,ankle)),0),vec(.455f,.455f,0),.0003f));
            prev[k]=mark;fixed[k]=leg.reaction>0;
        }
    }
    CHECK(planted>b->last/2);
    if(which==0)CHECK(!looksDown&&!looksAhead);
    if(which==1||which==4||which==5)CHECK(looksAhead>2);
    if(which==2||which==3||which==4)CHECK(looksDown>2);
    if(which==0){
        copy=p;
        int crossing=insertObject(&copy,BOX,vec(2,1.7f,0));
        Object *prop=copy.obj+crossing;
        CHECK(setKey(prop->keys,&prop->count,0,prop->base,0)>=0);
        CHECK(setKey(prop->keys,&prop->count,b->last,(Pose){vec(-2,1.7f,0)},0)>=0);
        CHECK(!validProject(&copy));
        prop->keys[1].pose.position.x=3;
        CHECK(validProject(&copy));
        CHECK(planBalance(&p,actor,b->last+1,DROP_FRONT,2));
        CHECK(nearPoint(p.drama.beats[1].from.position,end,.001f));
    }
    return 0;
}
static BOOL walkReply(Rehearsal *job,const WCHAR *request,WCHAR *response){
    if(job->completed==0){
        if(job->current!=0||!contains(request,L"walk_to"))return FALSE;
        lstrcpyW(response,L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"walk_to\\\",\\\"target\\\":2,\\\"line\\\":\\\"等一下。\\\",\\\"memory\\\":\\\"我想问问他。\\\"}\"}}]}");
    }else{
        if(job->current!=1||!contains(request,L"footfalls")||!contains(request,L"arrived_xy")||
            !contains(request,L"等一下。")||contains(request,L"我想问问他"))return FALSE;
        lstrcpyW(response,L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"wait\\\",\\\"target\\\":0,\\\"line\\\":\\\"怎么了？\\\",\\\"memory\\\":\\\"他走近了。\\\"}\"}}]}");
    }
    return TRUE;
}
static int replanTests(void){
    WCHAR msg[144];
    for(int i=0;i<3;i++){
        setup(&p,0);
        p.fps=i==0?24:i==1?25:30;
        int actor=insertObject(&p,ACTOR,vec(0,0,0));
        p.obj[actor].appearance=0;
        int now=p.fps/2;
        CHECK(planWalk(&p,actor,0,vec(0,3.8f,0),0));
        int old=p.drama.beats[0].last;
        int keep=committedSteps(&p.routes->walk,now);
        CHECK(keep>=2&&keep<7);
        copy=p;
        U64 start=ticks();
        CHECK(redirectWalk(&copy,actor,now,vec(1.45f,3.4f,0),0));
        int cost=(int)(ticks()-start);
        CHECK(nearPoint(copy.drama.beats[0].to.position,vec(1.45f,3.4f,0),.001f));
        CHECK(copy.drama.count==1&&validProject(&copy));
        for(int k=0;k<=now;k++){
            const WalkFrame *a=walkAt(&p.routes->walk,k),*b=walkAt(&copy.routes->walk,k);
            CHECK(digest(a,sizeof *a)==digest(b,sizeof *b));
        }
        U32 stamp=digest(&copy,sizeof copy);
        CHECK(!redirectWalk(&copy,actor,now,vec(20,0,0),0)&&stamp==digest(&copy,sizeof copy));
        copy=p;
        int extra=insertObject(&copy,ACTOR,vec(-2.1f,2.6f,0));
        Object *o=copy.obj+extra;
        o->walk=1;o->base.angle=-90;
        CHECK(setKey(o->keys,&o->count,0,o->base,0)>=0);
        CHECK(setKey(o->keys,&o->count,old,(Pose){vec(2.1f,2.6f,0),-90},0)>=0);
        CHECK(!validProject(&copy));
        start=ticks();
        CHECK(adaptWalk(&copy,now)&&validProject(&copy));
        int wait=(int)(ticks()-start);
        int stop=firstPause(&copy.routes->walk);CHECK(stop>=0);
        int pause=copy.routes->walk.pause[stop];
        CHECK(pause>0&&copy.drama.beats[0].last>old);
        CHECK(nearPoint(copy.drama.beats[0].to.position,p.drama.beats[0].to.position,.001f));
        CHECK(stagePose(&copy,o,old,NULL).position.x>2);
        int look=walkStepStart(&copy.routes->walk,stop)*p.fps/BALANCE_HZ;
        CHECK(focusYaw(&copy,actor,look,stagePose(&copy,copy.obj+actor,look,NULL))>.12f);
        CHECK(focusYaw(&copy,actor,old,stagePose(&copy,copy.obj+actor,old,NULL))==0);
        CHECK(focusYaw(&copy,actor,now,stagePose(&copy,copy.obj+actor,now,NULL))==0);
        // While waiting, change the goal again. Later steering must preserve
        // both the first redirection and the partially executed transfer.
        WalkPlan waiting=copy.routes->walk;
        int during=look+p.fps/3;
        CHECK(redirectWalk(&copy,actor,during,vec(-.65f,4.2f,0),0)&&validProject(&copy));
        CHECK(copy.routes->walk.pause[stop]==waiting.pause[stop]);
        CHECK(nearPoint(copy.drama.beats->to.position,vec(-.65f,4.2f,0),.001f));
        for(int j=0;j<=during;j++){
            const WalkFrame *a=walkAt(&waiting,j),*b=walkAt(&copy.routes->walk,j);
            CHECK(digest(a,sizeof *a)==digest(b,sizeof *b));
        }
        WalkPlan broken=waiting;broken.pause[stop]=16;
        CHECK(!walkTicks(&broken));
        broken=waiting;broken.pause[broken.count]=1;
        CHECK(!walkTicks(&broken));
        stamp=digest(&copy,sizeof copy);
        CHECK(!redirectWalk(&copy,actor,copy.drama.beats->last-1,vec(0,3,0),0)&&stamp==digest(&copy,sizeof copy));
        wsprintfW(msg,L"Replan %d fps kept %d contacts, redirect %d ms, crossing %d ms, yield %d ms, no history drift\r\n",
            p.fps,keep,cost,wait,250*pause);logLine(msg);
        copy=p;
        int box=insertObject(&copy,BOX,vec(0,2.8f,0));
        copy.obj[box].size=vec(.5f,.35f,1.2f);
        CHECK(!validProject(&copy));
        CHECK(adaptWalk(&copy,now)&&validProject(&copy));
        CHECK(firstPause(&copy.routes->walk)<0&&nearPoint(copy.drama.beats->to.position,vec(0,3.8f,0),.001f));
    }
    return 0;
}
static BOOL promenade(Project *stage,int actor){
    static Observation scene;
    Decision d;
    observeScene(stage,actor,0,&scene);
    if(!readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"walk_to\\\",\\\"target\\\":-3,\\\"via\\\":-1,\\\"line\\\":\\\"\\\",\\\"memory\\\":\\\"我经过了咖啡馆。\\\"}\"}}]}",&d))return FALSE;
    return d.via==-1&&planBeat(stage,&scene,&d);
}
static int throughTests(void){
    for(int i=0;i<3;i++){
        setup(&p,0);p.fps=i==0?24:i==1?25:30;
        int actor=insertObject(&p,ACTOR,vec(0,0,0));
        CHECK(planWalk(&p,actor,0,vec(0,3.5f,0),0));
        int j=p.routes->walk.count-1;
        int now=p.fps;
        WalkPlan prior=p.routes->walk;
        CHECK(extendWalk(&p,actor,now,vec(.35f,6.7f,0),0));
        CHECK(extendWalk(&p,actor,now+p.fps/2,vec(.12f,10.4f,0),0));
        CHECK(p.drama.count==1&&p.routes->walk.count>18&&validProject(&p));
        CHECK(digest(walkSamples(&prior),(BALANCE_HZ+1)*sizeof(WalkFrame))==
              digest(walkSamples(&p.routes->walk),(BALANCE_HZ+1)*sizeof(WalkFrame)));
        const WalkFrame *sample=walkSamples(&p.routes->walk);
        int lowest=2000;
        for(int t=0;t<walkTicks(&p.routes->walk);t++){
            const WalkFrame *f=sample+t;
            if(f->body.steps>=j-1&&f->body.steps<=j+1){
                CHECK(f->fatigue[0]>0&&f->travel>.9f);
                lowest=minI(lowest,(int)(1000*f->body.velocity.y));
            }
        }
        CHECK(lowest>450&&lowest<2000);
        WCHAR msg[110];wsprintfW(msg,L"Continuous %d fps, %d landings, first waypoint minimum %d mm/s, prefix exact\r\n",
            p.fps,p.routes->walk.count,lowest);logLine(msg);
    }
    setup(&p,0);
    insertObject(&p,STREET,vec(0,0,0));
    int actor=insertObject(&p,ACTOR,vec(.12f,-1.9f,0));
    CHECK(promenade(&p,actor));
    CHECK(p.drama.count==1&&p.drama.beats->target==-3&&p.routes->walk.count>14&&validProject(&p));
    CHECK(nearPoint(p.drama.beats->to.position,vec(.12f,7.2f,0),.001f));
    float nearest=10;
    for(int i=0;i<p.drama.beats->last;i++){
        Vec v=sub(stagePose(&p,p.obj+actor,i,NULL).position,vec(-1.18f,1.8f,0));
        if(dot(v,v)<.25f){
            Vec speed=walkAt(&p.routes->walk,i)->body.velocity;
            CHECK(speed.x*speed.x+speed.y*speed.y>.45f*.45f);
        }
        nearest=clamp(root(dot(v,v)),0,nearest);
    }
    CHECK(nearest<.25f);
    logLine(L"Continuous offline actor decision via cafe to promenade PASS\r\n");return 0;
}
static int lifeTests(void){
    static Object body;
    static StudyPose sample;
    WCHAR msg[162];
    for(int k=0;k<3;k++){
        setup(&p,0);p.fps=k==0?24:k==1?25:30;
        p.frames=p.cut=p.night=p.fog=16*p.fps;
        insertObject(&p,ACTOR,vec(0,0,0));
        p.obj->appearance=0;
        p.profiles->physique=(Physique){72,100,100,100};
        CHECK(planWalk(&p,0,0,vec(0,4,0),0));
        int hit=(p.fps*3+4)/5;
        const LifeSample *states=lifeTrack(&p,0);
        U32 seen=digest(states,(hit+1)*sizeof *states);
        CHECK(disturbWalk(&p,0,hit,DROP_LEFT,2));
        int end=p.drama.beats->last;
        states=lifeTrack(&p,0);
        CHECK(seen==digest(states,(hit+1)*sizeof *states));
        CHECK(states[hit+p.fps/3].alert>.1f&&states[end].work>.14f&&
              states[end+1].work>.95f*states[end].work&&states[end+6*p.fps].work<.24f*states[end].work);
        float excursion=0,wristJump=0,peakSwallow=0,shift=0,finger=0;
        Vec sole[2]={0},wrist={0},digit={0};
        for(int j=end;j<p.frames;j++){
            Pose mark=stagePose(&p,p.obj,j,&body);
            Rig r={.cs=1,.shape=&p.profiles->shape};
            authoredCues(&r,&p,0,&body,mark,j);
            capturePose(&r,&body,mark,j,p.fps,&sample);
            if(j>end){
                float shiftRate=states[j].breath-states[j-1].breath;
                CHECK(shiftRate>-.02f&&shiftRate<.07f);
                for(int foot=0;foot<2;foot++){
                    LegPose leg=sample.motion.leg[foot];
                    if(j==end+1)sole[foot]=leg.sole;
                    CHECK(nearPoint(leg.sole,sole[foot],.00001f));
                    Vec thigh=sub(leg.hip,leg.knee),calf=sub(leg.knee,leg.ankle);
                    CHECK(nearPoint(vec(root(dot(thigh,thigh)),root(dot(calf,calf)),0),vec(.455f,.455f,0),.0001f));
                }
                CHECK(sample.motion.rightSupport>.31f&&sample.motion.rightSupport<.69f);
            }
            Vec hand=sample.arm[0].wrist;
            Vec tip=sub(sample.arm[0].finger[2][3],hand);
            if(j==end+1){
                Vec jump=sub(hand,wrist);
                wristJump=root(dot(jump,jump));digit=tip;
            }
            if(j>end){
                Vec d=sub(tip,digit);
                finger=clamp(root(dot(d,d)),finger,1);
            }
            wrist=hand;
            excursion=clamp(r.expression.swallow,excursion,1);
            shift=clamp(states[j].shift*states[j].shift,shift,1);
            peakSwallow=clamp(states[j].swallow,peakSwallow,1);
        }
        wsprintfW(msg,L"Life %d fps, workload end/6s %d/%d, sway %d um, finger %d um, wrist seam %d um, swallow %d\r\n",
            p.fps,(int)(states[end].work*1000),(int)(states[end+6*p.fps].work*1000),(int)(1e6f*root(shift)),
            (int)(finger*1e6f),(int)(wristJump*1e6f),(int)(excursion*1000));logLine(msg);
        CHECK(peakSwallow>.5f&&excursion>.5f&&shift>.000064f&&finger>.002f&&wristJump<.01f);
        U32 all=digest(states,p.frames*sizeof *states);
        copy=p;copy.profiles->physique.endurance=76;
        CHECK(digest(lifeTrack(&copy,0),copy.frames*sizeof *states)!=all);
        CHECK(digest(lifeTrack(&p,0),p.frames*sizeof *states)==all);
    }
    return 0;
}
static int movingImpulseTests(void){
    static const Vec axis[]={{0,1,0},{0,-1,0},{-1,0,0},{1,0,0}};
    static const float impulse[]={0,4,7,9};
    WCHAR msg[154];
    float peak[2]={0};
    int trials=0,largest=0;
    // Sample 20 phases of the gait, including transfers immediately
    // before touchdown. A failed recovery must never replace the take.
    if(argument(L"--test")){
        setup(&p,0);insertObject(&p,ACTOR,vec(0,0,0));p.obj->appearance=0;
        CHECK(planWalk(&p,0,0,vec(0,5,0),0));
        int pass[3]={0};
        U32 clean=digest(&p,sizeof p);
        for(int d=0;d<4;d++)for(int strength=1;strength<=3;strength++)for(int t=0;t<20;t++){
            copy=p;
            if(disturbWalk(&copy,0,14+t*2,d,strength))pass[strength-1]++;
            else CHECK(digest(&copy,sizeof copy)==clean);
        }
        wsprintfW(msg,L"Impulse phase sweep, 4/7/9 Ns accepted %d/%d/%d of 80 each, rejected edits unchanged\r\n",
            pass[0],pass[1],pass[2]);logLine(msg);
        CHECK(pass[0]==80&&pass[1]>=72&&pass[2]>=60);
    }
    for(int rate=0;rate<3;rate++){
        setup(&p,0);p.fps=rate==0?24:rate==1?25:30;
        insertObject(&p,ACTOR,vec(0,0,0));p.obj->appearance=0;
        CHECK(planWalk(&p,0,0,vec(0,5,0),0));
        int frame=(p.fps*3+4)/5;
        int tick=(frame*BALANCE_HZ+p.fps/2)/p.fps;
        U32 bytes=(tick+1)*sizeof(WalkFrame);
        U32 seen=digest(walkSamples(&p.routes->walk),bytes);
        for(int dir=0;dir<4;dir++)for(int power=1;power<=3;power++){
            copy=p;
            CHECK(disturbWalk(&copy,0,frame,dir,power));
            const WalkPlan *w=&copy.routes->walk;
            int n=walkTicks(w);
            const WalkFrame *a=walkSamples(w);
            CHECK(copy.drama.count==1&&digest(a,bytes)==seen);
            Vec delivered={0};
            float guard=0,reach=0;
            for(int j=tick+1;j<=n;j++){
                const BalanceFrame *f=&a[j].body,*last=&a[j-1].body;
                Vec net=add(f->push,f->force);net.z-=9.81f*f->mass;
                CHECK(nearPoint(sub(f->velocity,last->velocity),mul(net,1/(BALANCE_HZ*f->mass)),.00001f));
                CHECK(nearPoint(sub(f->spin,last->spin),mul(f->torque,1.f/BALANCE_HZ),.0002f));
                for(int k=0;k<2;k++){
                    if(f->load[k]>0&&last->load[k]>0)CHECK(nearPoint(f->foot[k],last->foot[k],.00001f));
                    CHECK(!(f->lift[k]>0&&f->load[k]>0));
                }
                delivered=add(delivered,mul(f->push,1.f/BALANCE_HZ));
                if(j<=tick+REFLEX_TICKS)CHECK(a[j].startle==0);
                guard=clamp(a[j].startle,guard,1);
                if(f->steps!=last->steps)reach=clamp(dot(a[j].placement,axis[dir]),reach,1);
            }
            CHECK(nearPoint(delivered,mul(axis[dir],impulse[power]),.002f));
            CHECK(guard>.040f&&reach>.002f&&a[n].startle<.002f&&settledWalk(w));
            largest=maxI(largest,(int)(reach*1000));trials++;
        }
        copy=p;
        CHECK(disturbWalk(&copy,0,frame+p.fps,1,1)&&disturbWalk(&copy,0,frame,2,2));
        CHECK(disturbWalk(&copy,0,frame+2*p.fps,0,1)&&disturbWalk(&copy,0,frame+3*p.fps,3,2));
        CHECK(copy.routes->walk.pushes[0].tick==tick&&validProject(&copy));
        U32 full=digest(&copy,sizeof copy);
        CHECK(!disturbWalk(&copy,0,frame+4*p.fps,1,1)&&full==digest(&copy,sizeof copy));
        CHECK(!disturbWalk(&p,0,p.drama.beats->last-2,1,3));
        CHECK(disturbWalk(&p,0,frame,3,2)&&!disturbWalk(&p,0,frame+1,0,2));
        CHECK(redirectWalk(&p,0,frame+3,vec(.76f,5.65f,0),0)&&p.routes->walk.pushes[0].tick==tick);
        if(rate==0&&argument(L"--test")){
            CHECK(saveProject(L"MovingPush.ehp",&copy)&&loadProject(L"MovingPush.ehp",&p));
            CHECK(digest(&p,sizeof p)==full);
        }
    }
    for(int k=0;k<2;k++){
        setup(&p,0);insertObject(&p,ACTOR,vec(0,0,0));p.obj->appearance=0;
        p.profiles->physique.kg=k?94:56;
        CHECK(planWalk(&p,0,0,vec(0,4,0),0));
        copy=p;CHECK(disturbWalk(&copy,0,15,DROP_LEFT,2));
        const WalkFrame *free=walkSamples(&p.routes->walk),*hit=walkSamples(&copy.routes->walk);
        for(int i=150;i<390;i++)peak[k]=clamp(free[i].body.com.x-hit[i].body.com.x,peak[k],1);
    }
    wsprintfW(msg,L"Mobile %d trials, max landing change %d mm, 7 Ns deviation 56/94 kg %d/%d um\r\n",
        trials,largest,(int)(peak[0]*1e6f),(int)(peak[1]*1e6f));logLine(msg);
    CHECK(peak[0]>1.25f*peak[1]&&peak[1]>.006f);
    return 0;
}
static int physiqueTests(void){
    setup(&p,0);insertObject(&p,ACTOR,vec(0,0,0));
    p.obj[0].appearance=0;
    p.profiles[0].physique=(Physique){72,100,100,100};
    CHECK(planWalk(&p,0,0,vec(0,4,0),0));
    WalkPlan plan=p.routes->walk;
    int reference=walkTicks(&plan);
    const WalkFrame *sample=walkSamples(&plan);
    float rested=sample[reference].fatigue[0];
    int slow=0,fast=0;
    for(int i=0;i<8;i++){
        Physique a={(U8)(i&1?120:45),(U8)(i&2?130:70),(U8)(i&4?110:80),100};
        plan.physique=a;
        int n=walkTicks(&plan);
        CHECK(n>0&&settledWalk(&plan));
        const BalanceFrame *f=&walkSamples(&plan)[n].body;
        CHECK(f->mass==a.kg&&f->force.z>9.65f*a.kg&&f->force.z<9.98f*a.kg);
        if(i==2)slow=n;
        if(i==6)fast=n;
    }
    CHECK(slow>reference&&fast<reference);
    plan=p.routes->walk;plan.physique.endurance=70;
    float tired=walkSamples(&plan)[reference].fatigue[0];
    plan.physique.endurance=130;
    float fit=walkSamples(&plan)[reference].fatigue[0];
    CHECK(tired>rested&&rested>fit);
    plan.physique.cadence=111;CHECK(!walkTicks(&plan));
    p.profiles[0].physique=(Physique){82,112,94,110};
    int next=p.drama.beats->last+1;
    copy=p;CHECK(planWalk(&p,0,next,vec(0,7,0),0));
    CHECK(planWalk(&copy,0,next+5*p.fps,vec(0,7,0),0));
    const WalkPlan *second=&p.routes[1].walk;
    CHECK(p.routes->walk.physique.kg==72&&second->physique.kg==82&&
          second->initialLoss[0]>copy.routes[1].walk.initialLoss[0]&&copy.routes[1].walk.initialLoss[0]>0);
    CHECK(planBalance(&p,0,p.drama.beats[1].last+1,DROP_FRONT,2));
    CHECK(balanceAt(p.drama.beats+2,p.routes+2,p.drama.beats[2].first,p.fps,1,1)->mass==82);
    copy=p;
    CHECK(disturbWalk(&copy,0,15,DROP_LEFT,3)&&validProject(&copy));
    CHECK(digest(&copy.drama,sizeof copy.drama)==digest(&p.drama,sizeof p.drama));
    CHECK(digest(copy.routes[1].walk.initialLoss,sizeof second->initialLoss)!=
          digest(second->initialLoss,sizeof second->initialLoss));
    CHECK(digest(copy.routes+2,sizeof(Route))==digest(p.routes+2,sizeof(Route)));
    if(argument(L"--test")){
        CHECK(saveProject(L"Physique.ehp",&p)&&loadProject(L"Physique.ehp",&copy));
        CHECK(digest(&p,sizeof p)==digest(&copy,sizeof copy));
        const WCHAR *old=L"..\\ContinuousWalk\\Walk.ehp";
        if(GetFileAttributesW(old)!=INVALID_FILE_ATTRIBUTES){
            CHECK(loadProject(old,&copy)&&copy.routes->walk.count==20&&copy.frames==282);
            CHECK(!copy.routes->walk.physique.kg&&!copy.profiles[1].physique.kg);
            logLine(L"Legacy EHP6 continuous walk and clean physique defaults PASS\r\n");
        }
    }
    WCHAR msg[136];
    wsprintfW(msg,L"Physique 8 extremes, cadence %d -> %d ticks, endurance loss %d / %d / %d bp, carry %d bp PASS\r\n",
        slow,fast,(int)(10000*tired),(int)(10000*rested),(int)(10000*fit),second->initialLoss[0]);logLine(msg);
    return 0;
}
static int wallTests(void){
    static DropMap map;
    setup(&p,0);p.fps=24;
    insertObject(&p,ACTOR,vec(0,0,0));p.obj->appearance=0;
    p.profiles[0].physique=(Physique){72,104,98,91};
    int wall=insertObject(&p,BOX,vec(.80f,2,0));
    p.obj[wall].size=vec(.10f,6,2.15f);
    CHECK(planWalk(&p,0,0,vec(0,5,0),0));
    for(int d=0;d<2;d++)for(int n=0;n<4;n++){
        copy=p;
        static const float distance[]={.59f,.95f,1.02f,3.5f};
        copy.obj[wall].base.position.x=distance[n]*(d?-1:1);
        U32 before=digest(&copy,sizeof copy);
        BOOL ok=pushWalkingActor(&copy,0,36,d?DROP_LEFT:DROP_RIGHT,6,TRUE);
        const Beat *b=copy.drama.beats+1;
        if(!n){CHECK(!ok&&before==digest(&copy,sizeof copy));continue;}
        CHECK(ok&&copy.drama.count==2&&copy.routes[1].drop.rise);
        const DropSample *f=dropPose(&copy,0,b,b->first,&map);
        int contact=0,lead=0,hit=0;
        float pressure=0,impulse=0,minHead=2;
        for(int j=1;j<=3*DROP_HZ;j++){
            f=dropAt(&map.scene,j);
            float load=f->palmWall[!d];
            if(f->reach[!d]>.1f&&!lead)lead=j;
            if(load>1){
                if(!hit)hit=j;contact++;
                impulse+=load/DROP_HZ;
                if(load>pressure)pressure=load;
            }
            if(f->pos[D_HEAD].z<minHead)minHead=f->pos[D_HEAD].z;
            if(load>1){
                Vec surface=add(b->from.position,turn(f->pos[D_HAND+!d],b->from.angle));
                float gap=distance[n]-.05f-surface.x*(d?-1:1);
                CHECK(gap>.01f&&gap<.026f);
            }
        }
        if(n==3){
            CHECK(!hit&&!lead&&!impulse);
            int t=DROP_HZ*DROP_SECONDS;
            const DropSample *land=dropAt(&map.scene,t);
            if(land->speed>1.1f){
                CHECK(dropAt(&map.scene,t+1)->strategy==RISE_WAIT);
                CHECK(dropAt(&map.scene,t+DROP_HZ/2)->phase==RISE_REACH);
            }
            continue;
        }
        WCHAR line[180];
        wsprintfW(line,L"Wall test %d x%d fall %d up %d lead %d hit %d for %d peak %d Ns x1000 %d head %d end %d,%d\r\n",
            d,n,b->first,copy.routes[1].drop.rise,lead,hit,contact,(int)pressure,(int)(1000*impulse),(int)(minHead*1000),
            (int)(1000*b->to.position.x),(int)(1000*b->to.position.y));logLine(line);
        CHECK(hit>lead&&lead>0&&contact>30&&impulse>2&&impulse<60&&pressure<1200&&minHead<.4f);
        if(!d&&n==1){
            const LifeSample *life=lifeTrack(&copy,0);
            float flinch=0,pant=0,jaw=0,brace=0;
            CHECK(!life[b->first-1].falling&&life[b->first].falling);
            for(int j=b->first;j<=b->last;j++){
                CHECK(life[j].falling);
                Object actor;
                Pose mark=stagePose(&copy,copy.obj,j,&actor);
                Rig r={.cs=1,.shape=&copy.profiles[0].shape};
                authoredCues(&r,&copy,0,&actor,mark,j);
                const Expression *e=&r.expression;
                CHECK(r.drop&&e->jawSin==sine(.096f*e->jaw)&&e->jaw==r.speech);
                const DropSample *q=r.drop->sample;
                Vec neck=sub(q->pos[D_HEAD],mul(q->head.up,.113f));
                CHECK(nearPoint(life[j].neck,add(mark.position,turn(neck,mark.angle)),.0001f));
                flinch=clamp(life[j].flinch,flinch,1);
                pant=clamp(life[j].pant,pant,1);jaw=clamp(e->jaw,jaw,1);
                brace=clamp(life[j].bracing,brace,1);
            }
            wsprintfW(line,L"React pant %d, jaw %d, blink %d, palm %d permille\r\n",
                (int)(1000*pant),(int)(1000*jaw),(int)(1000*flinch),(int)(1000*brace));logLine(line);
            CHECK(flinch>.45f&&pant>.34f&&jaw>.14f&&brace>.1f);
            U32 baseline=digest(life,copy.frames*sizeof *life);
            copy.obj[wall].base.position.x+=3;
            life=lifeTrack(&copy,0);
            CHECK(digest(life,copy.frames*sizeof *life)!=baseline);
            for(int j=b->first;j<b->last;j++)CHECK(!life[j].bracing);
            copy.obj[wall].base.position.x=distance[n];
            CHECK(digest(lifeTrack(&copy,0),copy.frames*sizeof *life)==baseline);
            copy.frames=copy.cut=b->last+1+2*copy.fps;
            life=lifeTrack(&copy,0);
            Vec sole[2];float headTravel=0;
            for(int j=b->last;j<copy.frames;j++){
                Object actor;
                Pose mark=stagePose(&copy,copy.obj,j,&actor);
                Rig r={.cs=1,.shape=&copy.profiles[0].shape};
                authoredCues(&r,&copy,0,&actor,mark,j);
                CHECK(r.drop&&life[j].held==(j>b->last));
                const DropSample *q=r.drop->sample;
                Vec neck=sub(q->pos[D_HEAD],mul(q->head.up,.113f));
                CHECK(nearPoint(life[j].neck,add(mark.position,turn(neck,mark.angle)),.0001f));
                for(int k=0;k<2;k++){
                    if(j==b->last)sole[k]=q->pos[D_ANKLE+k];
                    else CHECK(nearPoint(sole[k],q->pos[D_ANKLE+k],.00001f));
                }
                Vec delta=sub(life[j].neck,life[b->last].neck);
                headTravel=clamp(root(dot(delta,delta)),headTravel,1);
            }
            CHECK(headTravel>.002f&&headTravel<.032f);
        }
    }
    return 0;
}
static int transitionTests(void){
    static DropMap map;
    int recovered=0,fallen=0,rose=0;
    float seam=0,translation=0,rotation=0;
    float onFoot=0,skin=0,cheek=0,rest=0;
    for(int rate=0;rate<3;rate++){
        setup(&p,0);p.fps=rate==0?24:rate==1?25:30;
        insertObject(&p,ACTOR,vec(0,0,0));p.obj->appearance=0;
        CHECK(planWalk(&p,0,0,vec(0,5,0),0));
        U32 bytes=(BALANCE_HZ+1)*sizeof(WalkFrame);
        U32 prefix=digest(walkSamples(&p.routes->walk),bytes);
        for(int d=0;d<4;d++)for(int power=4;power<=6;power++){
            copy=p;
            CHECK(pushWalkingActor(&copy,0,p.fps,d,power,TRUE)&&validProject(&copy));
            const WalkPlan *plan=&copy.routes->walk;
            CHECK(digest(walkSamples(plan),bytes)==prefix);
            if(copy.drama.count==1){CHECK(settledWalk(plan));recovered++;continue;}
            fallen++;
            Beat *b=copy.drama.beats+1;
            CHECK(plan->interrupted&&b->first==lossFrame(plan)&&b->first==b[-1].last+1);
            const DropSample *f=dropPose(&copy,0,b,b->first,&map);
            const DropEntry *e=&map.scene.entry;
            CHECK(f&&f->speed>.1f&&f->guard>0&&e->mass==72);
            CHECK(dot(e->headUp,f->head.up)>.9999f&&dot(e->headRight,f->head.right)>.995f);
            CHECK(digest(&e->field,sizeof e->field)==digest(&f->field,sizeof f->field));
            CHECK(f->skinLag>.00001f&&f->skinLag<=.00901f);
            for(int k=0;k<2;k++){
                const ClothLag *g=e->garment.side[k];
                CHECK(nearPoint(f->cloth[D_ELBOW+k].drift,g[0].drift,.000001f));
                CHECK(nearPoint(f->cloth[D_KNEE+k].rate,g[1].rate,.000001f));
                CHECK(nearPoint(f->cloth[D_SHOULDER+k].drift,g[2].drift,.000001f));
                CHECK(dot(g[2].drift,g[2].drift)>.00000001f);
            }
            onFoot=clamp(f->skinLag,onFoot,.0091f);
            // Same segment mass distribution as initBody. Integrate the
            // sampled velocities independently, about the new centroid.
            static const float kg[]={8,8,4.3f,4.3f,10,10,5.1f,1.8f,1.8f,.93f,.93f,.48f,.48f,
                6.7f,6.7f,1.9f,1.9f,.59f,.59f};
            float total=0;
            Vec vel={0},com={0},spin={0};
            for(int i=0;i<D_COUNT;i++){
                total+=kg[i];vel=add(vel,mul(f->cloth[i].velocity,kg[i]));
                com=add(com,mul(f->pos[i],kg[i]));
                Vec err=sub(e->point[i],f->pos[i]);
                seam=clamp(root(dot(err,err)),seam,100);
            }
            com=mul(com,1/total);
            for(int i=0;i<D_COUNT;i++)
                spin=add(spin,mul(cross(sub(f->pos[i],com),f->cloth[i].velocity),kg[i]*e->mass/total));
            Vec dv=sub(mul(vel,1/total),e->linear),dw=sub(spin,e->spin);
            translation=clamp(root(dot(dv,dv)),translation,100);
            rotation=clamp(root(dot(dw,dw)),rotation,100);
            f=dropPose(&copy,0,b,b->first+3*p.fps,&map);
            CHECK(f&&f->pos[D_HEAD].z<.45f&&f->contacts>=2);
            rest=clamp(f->skinLag,rest,1);
            const DropSample *samples=dropAt(&map.scene,0);
            for(int t=1;t<=3*DROP_HZ;t++){
                const DropSample *z=samples+t;
                CHECK(z->skinLag<=.00901f);
                skin=clamp(z->skinLag,skin,1);
                cheek=clamp(root(dot(z->cheekLag,z->cheekLag)),cheek,1);
            }
            f=dropPose(&copy,0,b,b->last,&map);
            CHECK(f&&f->phase==RISE_BALANCE&&f->torso.up.z>.985f);
            rose++;
        }
        copy=p;
        CHECK(pushWalkingActor(&copy,0,p.fps,DROP_LEFT,6,FALSE)&&copy.drama.count==2);
        CHECK(!copy.routes[1].drop.rise&&validProject(&copy));
        copy.drama.beats[1].from.position.x+=.02f;CHECK(!validProject(&copy));
        copy=p;copy.routes[0].walk.interrupted=1;CHECK(!validProject(&copy));
        copy=p;CHECK(planBalance(&copy,0,p.drama.beats[0].last+1,DROP_FRONT,1));
        U32 original=digest(&copy,sizeof copy);
        CHECK(!pushWalkingActor(&copy,0,p.fps,DROP_RIGHT,6,TRUE)&&digest(&copy,sizeof copy)==original);
        if(!rate&&argument(L"--test")){
            CHECK(pushWalkingActor(&p,0,p.fps,DROP_RIGHT,6,TRUE)&&saveProject(L"Transition.ehp",&p));
            CHECK(loadProject(L"Transition.ehp",&copy)&&digest(&copy,sizeof copy)==digest(&p,sizeof p));
        }
    }
    WCHAR line[180];
    wsprintfW(line,L"Transition 36 trials, %d recovered %d fell %d rose, joint projection %d um, velocity %d um/s, spin %d micro Nms\r\n",
        recovered,fallen,rose,(int)(seam*1e6f),(int)(translation*1e6f),(int)(rotation*1e6f));logLine(line);
    CHECK(recovered&&fallen&&fallen==rose&&translation<.0001f&&rotation<.001f&&seam<.005f);
    wsprintfW(line,L"Contact track maximum entry/skin/cheek/rest %d/%d/%d/%d um\r\n",
        (int)(onFoot*1e6f),(int)(skin*1e6f),(int)(cheek*1e6f),(int)(rest*1e6f));logLine(line);
    CHECK(cheek>.0003f&&cheek<.0028f&&skin>onFoot&&rest<.002f);
    TissueLag lag={0};
    moveTissue(&lag,vec(1,0,0),0,0,1.f/240);
    CHECK(lag.skin.x<lag.deep.x&&lag.deep.x<0);
    for(int t=0;t<240;t++)moveTissue(&lag,vec(0,0,0),0,0,1.f/240);
    CHECK(nearPoint(lag.skin,vec(0,0,0),.00001f));
    return 0;
}
static int intentTests(void){
    CHECK(!wallTests());
    CHECK(!transitionTests());
    CHECK(!lifeTests());
    CHECK(!movingImpulseTests());
    CHECK(!physiqueTests());
    CHECK(!throughTests());
    CHECK(!replanTests());
    setup(&p,0);insertObject(&p,ACTOR,vec(0,0,0));
    CHECK(planWalk(&p,0,0,vec(0,15,0),0));
    CHECK(p.routes->walk.count>=29&&validProject(&p));
    WalkPlan *longWalk=&p.routes->walk;
    longWalk->pause[6]=5;longWalk->pause[19]=7;
    p.drama.beats->last=(walkTicks(longWalk)*p.fps+BALANCE_HZ-1)/BALANCE_HZ;
    p.frames=maxI(p.frames,p.drama.beats->last+1);
    CHECK(settledWalk(longWalk));CHECK(validProject(&p));
    if(argument(L"--test")){
        CHECK(saveProject(L"Long-walk.ehp",&p)&&loadProject(L"Long-walk.ehp",&copy));
        CHECK(digest(&p,sizeof p)==digest(&copy,sizeof copy));
    }
    logLine(L"Continuous 15 m, pauses at steps 6 and 19, stable endpoint PASS\r\n");
    const WCHAR *archive=L"..\\AdaptiveWalk\\Walk.ehp";
    if(argument(L"--test")&&GetFileAttributesW(archive)!=INVALID_FILE_ATTRIBUTES){
        CHECK(loadProject(archive,&copy)&&copy.routes->walk.pause[3]==7);
        CHECK(copy.frames==196&&copy.profiles[2].photo&&getPhoto(copy.profiles[2].photo));
        logLine(L"Legacy EHP5 crossing, 1750 ms hold, portrait and 196 frames PASS\r\n");
    }
    for(int i=0;i<7;i++)CHECK(!checkIntent(i));
    setup(&p,0);
    CHECK(insertObject(&p,ACTOR,vec(0,0,0))==0);
    CHECK(insertObject(&p,ACTOR,vec(0,3.8f,0))==1);
    CHECK(insertObject(&p,ACTOR,vec(20,0,0))==2);
    Rehearsal *job=allocate(sizeof *job);
    job->project=p;job->rounds=2;job->open=TRUE;
    lstrcpyW(job->provider.model,L"offline");
    CHECK(rehearse(job,walkReply)&&job->completed==2);
    p=job->project;release(job);
    const Beat *arrive=p.drama.beats;
    CHECK(arrive->action==WALK_TO&&arrive->target==2&&arrive->to.position.y>2.6f);
    CHECK(arrive[1].first==arrive->last+1&&arrive[1].actor==2&&contains(arrive[1].line,L"怎么了"));
    CHECK(continueShot(&p,&copy)&&nearPoint(copy.obj->base.position,arrive->to.position,.001f));
    CHECK(contains(copy.prior[0].notes,L"我想问问他")&&!contains(copy.prior[1].notes,L"我想问问他"));
    CHECK(contains(copy.prior[1].notes,L"新位置站稳")&&!contains(copy.prior[2].notes,L"新位置站稳"));
    logLine(L"Walking turn anticipation, ground attention, dialogue and shot continuity PASS\r\n");
    setup(&p,0);insertObject(&p,ACTOR,vec(0,0,0));
    int block=insertObject(&p,BOX,vec(0,1.45f,0));p.obj[block].size=vec(18,.2f,2);
    U32 stamp=digest(&p,sizeof p);
    CHECK(!planWalk(&p,0,0,vec(0,3,0),0)&&!planWalk(&p,0,60*p.fps-3,vec(1,0,0),0));
    CHECK(digest(&p,sizeof p)==stamp);
    setup(&p,0);
    CHECK(insertObject(&p,STREET,vec(0,0,0))==0);
    CHECK(insertObject(&p,ACTOR,vec(-.45f,0,0))==1);
    p.obj[1].base.angle=90;
    CHECK(planWalk(&p,1,0,vec(-2.85f,0,0),0));
    CHECK(nearPoint(p.drama.beats[0].to.position,vec(-2.85f,0,.093f),.001f));
    CHECK(planWalk(&p,1,p.drama.beats[0].last+1,vec(-.45f,0,0),0));
    CHECK(nearPoint(p.drama.beats[1].to.position,p.obj[1].base.position,.001f));
    CHECK(validProject(&p));
    p.obj[0].base.position.y=1.8f;
    CHECK(!validProject(&p));
    logLine(L"Walking up the harbour kerb, turning and descending PASS\r\n");
    logLine(L"Intent observation, privacy, obstruction, re-seek, planted soles and next mark PASS\r\n");
    return 0;
}
static int balanceTracks(void){
    CHECK(forwardTests());
    CHECK(!checkBalanceTrack(24,DROP_FRONT,180,100));
    CHECK(!checkBalanceTrack(25,DROP_BACK,166,89));
    CHECK(!checkBalanceTrack(30,DROP_LEFT,150,120));
    CHECK(!checkBalanceTrack(24,DROP_RIGHT,205,80));
    logLine(L"Forward 24/25/30 fps, follow-up marks, shoes, muscle capture and reverse seeks PASS\r\n");
    return 0;
}
static int checkDropTrack(int fps,int direction,int height,int level){
    static StudyPose pose;
    static DropMap cache;
    static Object actor;
    setup(&p,0);p.fps=fps;
    CHECK(insertObject(&p,ACTOR,vec(.3f,-.7f,0))==0);
    p.obj[0].base.angle=direction*43.f;
    p.profiles[0].shape.height=height;
    int floor=insertObject(&p,GROUND,vec(0,0,0));
    p.obj[floor].appearance=direction==DROP_RIGHT;
    CHECK(planDrop(&p,0,2,direction,level)&&validProject(&p));
    const Beat *b=p.drama.beats;
    CHECK(!lastDrop(&p,b->actor,1)&&lastDrop(&p,b->actor,b->last+16)==b);
    copy=p;copy.routes[0].drop.direction=4;CHECK(!validProject(&copy));
    copy=p;copy.routes[0].drop.level=0;CHECK(!validProject(&copy));
    copy=p;copy.drama.beats[0].last--;CHECK(!validProject(&copy));
    U32 stamp=digest(&p,sizeof p);
    CHECK(!planDrop(&p,0,b->last+1,direction,level)&&stamp==digest(&p,sizeof p));
    int contact=0;
    for(int frame=b->last;frame>=b->first;frame--){
        Pose mark=stagePose(&p,p.obj,frame,&actor);
        Rig r={.cs=1,.shape=&p.profiles[0].shape};
        authoredCues(&r,&p,0,&actor,mark,frame);
        capturePose(&r,&actor,mark,frame,fps,&pose);
        CHECK(r.drop&&pose.hasField&&pose.trunk.basis);
        const DropSample *f=dropPose(&p,0,b,frame,&cache);
        CHECK(f&&f->speed<18&&f->energy<10000&&f->contacts<=D_COUNT);
        for(int a=0;a<cache.count;a++){
            const Gel *g=cache.gel+cache.active[a];
            CHECK(g->minVolume>0&&g->maxVolume<1.45f&&g->volume>.98f&&g->volume<1.02f);
        }
        if(f->contacts>4)contact++;
        for(int k=0;k<2;k++){
            CHECK(nearPoint(pose.arm[k].elbow,f->pos[D_ELBOW+k],.0001f));
            CHECK(nearPoint(pose.arm[k].wrist,f->pos[D_WRIST+k],.0001f));
            CHECK(nearPoint(pose.motion.leg[k].knee,f->pos[D_KNEE+k],.0001f));
        }
        Vec point=add(mark.position,turn(f->pos[D_HIP],mark.angle)),normal=vec(0,0,-1);
        point.z-=f->pad[D_HIP].radius;
        deformDrop(&cache,&point,&normal);
        CHECK(point.z>=0&&dot(normal,normal)>.99f);
    }
    CHECK(contact&&stamp==digest(&p,sizeof p));
    return 0;
}
static int checkRiseTrack(int fps,int direction,int height){
    static StudyPose pose;
    static DropMap map;
    static Object actor;
    setup(&p,0);p.fps=fps;
    CHECK(insertObject(&p,ACTOR,vec(-.7f,1.32f,0))==0);
    p.obj[0].base.angle=direction*67.f;p.profiles[0].shape.height=height;
    int floor=insertObject(&p,GROUND,vec(0,0,0));
    p.obj[floor].size=vec(32,32,1);
    p.obj[floor].appearance=1;
    U32 hash=digest(&p,sizeof p);
    CHECK(!planRise(&p,0,0,direction,3)&&hash==digest(&p,sizeof p));
    p.obj[floor].appearance=0;
    CHECK(planRise(&p,0,1,direction,3)&&validProject(&p));
    const Beat *b=p.drama.beats;
    CHECK(b->last==1+7*fps&&p.frames==b->last+1);
    copy=p;copy.routes[0].drop.rise=2;CHECK(!validProject(&copy));
    copy=p;copy.drama.beats[0].to.position.x+=.07f;CHECK(!validProject(&copy));
    copy=p;copy.obj[floor].appearance=1;CHECK(!validProject(&copy));
    Pose end=stagePose(&p,p.obj,b->last+1,NULL);
    CHECK(nearPoint(end.position,b->to.position,.0001f)&&end.angle==b->to.angle);
    CHECK(!nearPoint(end.position,b->from.position,.1f));
    Vec previous={0};
    for(int j=1;j>=-3;j--){
        int frame=b->last+j;
        Pose mark=stagePose(&p,p.obj,frame,&actor);
        Rig r={.cs=cosine(mark.angle*DEG),.sn=sine(mark.angle*DEG),.origin=mark.position,.shape=&p.profiles[0].shape};
        authoredCues(&r,&p,0,&actor,mark,frame);
        capturePose(&r,&actor,mark,frame,fps,&pose);
        const DropSample *f=dropPose(&p,0,b,frame,&map);
        CHECK(r.drop&&f->phase==RISE_BALANCE);
        Vec head=add(mark.position,turn(r.drop->sample->pos[D_HEAD],mark.angle));
        CHECK(nearPoint(head,add(b->from.position,turn(f->pos[D_HEAD],b->from.angle)),.0001f));
        CHECK(nearPoint(pose.arm[0].wrist,add(b->from.position,turn(f->pos[D_WRIST],b->from.angle)),.0001f));
        if(j<1)CHECK(nearPoint(previous,head,.008f));
        previous=head;
    }
    CHECK(planDrop(&p,0,b->last+1,DROP_BACK,1));
    CHECK(nearPoint(p.drama.beats[1].from.position,end.position,.0001f)&&p.drama.beats[1].from.angle==end.angle);
    return 0;
}
static int checkFall(int fps,int mirror,int height,int level,BOOL expected){
    static StudyPose pose;
    setup(&p,0);p.fps=fps;
    float yaw=fps==24?0.f:fps==25?-45.f:93.f;
    insertObject(&p,ACTOR,vec(0,0,0));
    insertObject(&p,ACTOR,turn(vec(0,1.4f,0),yaw));
    for(int i=0;i<2;i++){
        p.obj[i].base.angle=yaw+180*i;
        p.obj[i].appearance=i;p.profiles[i].shape.height=i?170:height;
    }
    int patch=insertObject(&p,GROUND,vec(0,0,.001f));
    p.obj[patch].appearance=1;p.obj[patch].size=vec(2,2,1);
    WCHAR msg[200]={0};
    CHECK(planEffort(&p,0,0,0,TRUE,OFF_AXIS_HIT,mirror,level,msg));
    const Beat *b=p.drama.beats+2;
    const Brace *pair=&p.routes[2].brace;
    CHECK(validProject(&p)&&pair->soleGrip<.06f);
    copy=p;copy.obj[patch].appearance=0;CHECK(!validProject(&copy));
    Brace dry=*pair;dry.soleGrip=.72f;
    CHECK(!exchangeAt(&dry,3.4f)->balance.fall.start);
    // Sweep the substeps backwards, exercising the same history used by
    // random seeks. Compare impulse against the change of vertical speed.
    float h=pair->height[0],mass=72*pair->width[0]*pair->width[0]*h;
    int palmStart[2]={0},kneeStart=0;
    for(int i=816;i>0;i--){
        const Exchange *x=exchangeAt(pair,i/240.f);
        const Fall *f=&x->balance.fall;
        if(!f->start)continue;
        float error=f->impulse-mass*h*(f->initialDown-f->down);
        CHECK(error*error<.0001f&&x->defect<.0001f&&f->height>.21f);
        for(int k=0;k<2;k++){
            CHECK(f->palm[k]>=0&&f->pad[k]>=0);
            if(f->palm[k]){CHECK(f->open[k]==1);palmStart[k]=i;}
            if(f->pad[k])kneeStart=i;
            if(f->sole[k])CHECK(!x->balance.shoe[k].normal&&!dot(x->body->ankle[k],x->body->ankle[k]));
        }
    }
    if(expected)CHECK(palmStart[!mirror]&&palmStart[!mirror]<palmStart[mirror]&&palmStart[mirror]<kneeStart);
    else CHECK(!palmStart[0]&&!palmStart[1]&&!kneeStart);
    float gap=0,low=1,kneeError=0,skin=0,peakSpeed=0;
    int hands=0,knees=0,guard=0,handFrame=0;
    Vec prior={0};
    for(int frame=b->first;frame<=b->last;frame++){
        Object o;
        Pose mark=stagePose(&p,p.obj,frame,&o);
        Rig r={.cs=1,.shape=&p.profiles[0].shape};
        actorCues(&r,&p,0,&o,mark,frame);
        capturePose(&r,&o,mark,frame,fps,&pose);
        const Exchange *x=exchangeAt(pair,r.brace.time);
        const struct Recovery *v=&x->balance;
        const Fall *f=&v->fall;
        CHECK(x->defect<.0001f);
        if(!f->start)continue;
        if(f->guard>.3f&&!f->impact)guard++;
        if(f->palm[0]||f->palm[1])hands++;
        if(f->pad[0]||f->pad[1])knees++;
        if(f->age>.05f){
            float speed=separation(v->center,prior)*fps;
            if(speed>peakSpeed)peakSpeed=speed;
        }
        prior=v->center;
        for(int k=0;k<2;k++){
            ArmJoints *a=pose.arm+k;
            LegPose *l=pose.motion.leg+k;
            if(f->sole[k])CHECK(!v->shoe[k].normal);
            if(f->palm[k]){
                float error=separation(a->palm,f->hand[k]);
                if(error>gap){gap=error;handFrame=frame;}
            }
            if(f->pad[k]){
                Vec goal=f->knee[k];goal.z=.057f*pose.width*pose.height;
                float error=separation(l->knee,goal);
                if(error>kneeError){
                    kneeError=error;
                    if(error>.0005f){
                        Vec d=mul(sub(l->knee,goal),1000000);
                        wsprintfW(msg,L"Knee at %d time %d side %d delta %d %d %d um\r\n",
                            frame,(int)(f->age*1000),k,(int)d.x,(int)d.y,(int)d.z);logLine(msg);
                    }
                }
            }
            if(l->knee.z<low)low=l->knee.z;
            if(f->open[k])for(int i=0;i<5;i++)for(int j=0;j<3;j++){
                float z=pose.patch[k].pads[i][j].z;
                if(z<low)low=z;
            }
            FibreBand *band=&pose.field.side[k][SOFT_UPPER];
            float slide=separation(band->skin.pull,band->fascia.pull);
            if(slide>skin)skin=slide;
            Vec thigh=sub(l->hip,l->knee),shin=sub(l->knee,l->ankle);
            thigh.z/=pose.height;shin.z/=pose.height;
            CHECK(dot(thigh,thigh)>.454f*.454f&&dot(thigh,thigh)<.456f*.456f);
            CHECK(dot(shin,shin)>.454f*.454f&&dot(shin,shin)<.456f*.456f);
        }
        if(frame==b->last)CHECK(f->rise==1&&f->height>.99f&&!f->guard&&!f->palm[0]&&!f->pad[0]);
    }
    wsprintfW(msg,L"Fall %d fps h%d level %d hand frames %d knee %d palm %d um at %d knee %d um minZ %d um skin %d um speed %d mm/s\r\n",
        fps,height,level,hands,knees,(int)(gap*1.e6f),handFrame,(int)(kneeError*1.e6f),
        (int)(low*1.e6f),(int)(skin*1.e6f),(int)(peakSpeed*1000));
    logLine(msg);
    CHECK(expected?(hands>4&&knees>1&&guard>=3&&skin>.0001f):!hands);
    CHECK(gap<.0005f&&kneeError<.0005f&&low>=0&&skin<.00401f&&peakSpeed<2.6f);
    CHECK(continueShot(&p,&copy));
    CHECK(nearPoint(copy.obj->base.position,b->to.position,.0001f)&&copy.obj->base.angle==b->to.angle);
    return 0;
}
static int checkEffort(int event,int level,int mirror,int fps,int wall,int h0,int h1){
    static StudyPose pose[2];
    setup(&p,0);p.fps=fps;
    float yaw=fps==24?0.f:fps==25?-36.f:112.f;
    insertObject(&p,ACTOR,vec(0,0,0));
    insertObject(&p,ACTOR,turn(vec(0,1.4f,0),yaw));
    for(int k=0;k<2;k++){
        p.obj[k].base.angle=yaw+180*k;
        p.obj[k].appearance=k;p.profiles[k].shape.height=k?h1:h0;
    }
    if(wall){
        int k=insertObject(&p,BOX,turn(vec(mirror?-.75f:.75f,0,0),yaw));
        p.obj[k].size=vec(.12f,3.f,2.20f);p.obj[k].base.angle=yaw;
    }
    WCHAR msg[180]={0};
    if(!planEffort(&p,0,0,0,TRUE,event,mirror,level,msg)){logLine(msg);return 1;}
    const Beat *b=p.drama.beats+2;
    const Brace *pair=&p.routes[2].brace;
    CHECK(validProject(&p)&&!!pair->wallId==!!wall);
    Vec planted[2]={0};int held[2]={0},hits=0;
    float palm=0,sleeve=0;
    for(int f=b->first;f<=b->last;f++){
        Pose marks[2];
        for(int k=0;k<2;k++){
            Object o;
            marks[k]=stagePose(&p,p.obj+k,f,&o);
            Rig r={.cs=1,.shape=&p.profiles[k].shape};
            actorCues(&r,&p,k,&o,marks[k],f);
            capturePose(&r,&o,marks[k],f,fps,pose+k);
        }
        const Exchange *x=exchangeAt(pair,(float)(f-b->first)/fps-.60f);
        const struct Recovery *v=&x->balance;
        if(v->normal>0){
            hits++;
            Vec error=sub(pose->arm[!mirror].palm,v->hand);
            if(dot(error,error)>palm)palm=dot(error,error);
        }
        for(int j=0;j<2;j++){
            const LegPose *leg=pose->motion.leg+j;
            Vec foot=add(marks[0].position,turn(leg->sole,marks[0].angle));
            if(held[j]&&leg->flight==0)CHECK(nearPoint(foot,planted[j],.0002f));
            planted[j]=foot;held[j]=leg->flight==0;
            Vec thigh=sub(leg->hip,leg->knee),calf=sub(leg->knee,leg->ankle);
            thigh.z/=pose->height;calf.z/=pose->height;
            CHECK(dot(thigh,thigh)>.4545f*.4545f&&dot(thigh,thigh)<.4555f*.4555f);
            CHECK(dot(calf,calf)>.4545f*.4545f&&dot(calf,calf)<.4555f*.4555f);
            if(x->state.normal){
                Vec a=add(marks[0].position,turn(pose[0].patch[j].point,marks[0].angle));
                Vec d=add(marks[1].position,turn(pose[1].patch[1-j].point,marks[1].angle));
                Vec err=sub(a,d);
                if(dot(err,err)>sleeve){
                    sleeve=dot(err,err);
                    if(sleeve>.00000025f){
                        wsprintfW(msg,L"Reach at frame %d arm %d t %d ms wrist delta %d %d %d mm\r\n",
                            f,j,(int)(x->state.time*1000),(int)(1000*err.x),(int)(1000*err.y),(int)(1000*err.z));
                        logLine(msg);
                    }
                }
            }
        }
    }
    wsprintfW(msg,L"Effort %d level %d side %d fps %d wall frames %d palm %d um sleeve %d um\r\n",
        event,level,mirror,fps,hits,(int)(1.e6f*root(palm)),(int)(1.e6f*root(sleeve)));
    logLine(msg);
    CHECK(root(palm)<.0005f&&root(sleeve)<.0005f);
    if(wall&&level==3&&event==OFF_AXIS_HIT)CHECK(hits>3);
    CHECK(continueShot(&p,&copy));
    CHECK(nearPoint(copy.obj->base.position,b->to.position,.0001f)&&copy.obj->base.angle==b->to.angle);
    copy=p;copy.routes[2].brace.level=4;CHECK(!validProject(&copy));
    if(wall){copy=p;copy.obj[2].base.position.x+=.28f;CHECK(!validProject(&copy));}
    return 0;
}
static int checkBrace(int fps,float yaw,int h0,int h1,BOOL assist,BOOL slick,int event,int mirror){
    static StudyPose pose[2];
    setup(&p,0);p.fps=fps;
    insertObject(&p,ACTOR,vec(0,0,0));
    insertObject(&p,ACTOR,turn(vec(0,1.4f,0),yaw));
    for(int k=0;k<2;k++){
        p.obj[k].base.angle=yaw+180*k;
        p.obj[k].appearance=k;p.profiles[k].shape.height=k?h1:h0;
    }
    WCHAR msg[192]={0};
    if(!planExchange(&p,0,0,0,assist,event,mirror,msg)){logLine(msg);return 1;}
    p.routes[2].brace.slick=slick;
    CHECK(p.drama.count==3&&validProject(&p));
    Beat *b=p.drama.beats+2;
    Vec prev[2][2]={0};BOOL planted[2][2]={0};
    float peak=0,miss=0,retreat=0;
    int count=0,worst=0;
    for(int f=b->first;f<=b->last;f++){
        Pose marks[2];
        BraceState q=braceAt(&p.routes[2].brace,(float)(f-b->first)/fps);
        const Exchange *response=exchangeAt(&p.routes[2].brace,q.time);
        CHECK(response->defect<.0001f);
        if(event==PARTNER_PULL)CHECK(response->force<=0&&-response->force<=(slick?.115f:.55f)*q.normal+.001f);
        for(int k=0;k<2;k++){
            Object body;
            marks[k]=stagePose(&p,p.obj+k,f,&body);
            Rig rig={.cs=1,.shape=&p.profiles[k].shape};
            actorCues(&rig,&p,k,&body,marks[k],f);
            capturePose(&rig,&body,marks[k],f,fps,pose+k);
            for(int hand=0;hand<2;hand++){
                const LegPose *leg=&pose[k].motion.leg[hand];
                if(oblique(&p.routes[2].brace)){
                    Vec thigh=sub(leg->hip,leg->knee),calf=sub(leg->knee,leg->ankle);
                    thigh.z/=pose[k].height;calf.z/=pose[k].height;
                    CHECK(dot(thigh,thigh)>.4545f*.4545f&&dot(thigh,thigh)<.4555f*.4555f);
                    CHECK(dot(calf,calf)>.4545f*.4545f&&dot(calf,calf)<.4555f*.4555f);
                }
                Vec foot=add(marks[k].position,turn(leg->sole,marks[k].angle));
                if(planted[k][hand]&&leg->flight==0)CHECK(nearPoint(prev[k][hand],foot,.0002f));
                planted[k][hand]=leg->flight==0;prev[k][hand]=foot;
                if(k&&-leg->sole.y>retreat)retreat=-leg->sole.y;
            }
            CHECK(planted[k][0]||planted[k][1]);
        }
        if(q.normal>peak)peak=q.normal;
        if(q.normal>0){
            count++;
            for(int hand=0;hand<2;hand++){
                Vec sleeve=add(marks[0].position,turn(pose[0].patch[hand].point,marks[0].angle));
                Vec palm=add(marks[1].position,turn(pose[1].patch[1-hand].point,marks[1].angle));
                Vec delta=sub(sleeve,palm);
                float diff=root(dot(delta,delta));
                if(diff>miss){miss=diff;worst=f;}
                for(int i=0;i<5;i++)for(int j=0;j<3;j++){
                    Vec pad=pose[0].patch[hand].pads[i][j],digit=pose[1].patch[1-hand].pads[i][j];
                    if(diff>.00048f){wsprintfW(msg,L"Contact %d at %d side %d palm %d um\r\n",event,f,hand,(int)(diff*1e6f));logLine(msg);return 1;}
                    CHECK(nearPoint(add(marks[0].position,turn(pad,marks[0].angle)),
                        add(marks[1].position,turn(digit,marks[1].angle)),.0005f));
                }
            }
        }
    }
    wsprintfW(msg,L"Brace %d/%d %d fps, contact %d, peak %d N, palm miss %d um at %d, back step %d mm\r\n",
        h0,h1,fps,count,(int)peak,(int)(miss*1e6f),worst,(int)(retreat*1000));
    logLine(msg);
    if(event)CHECK(count>fps/3&&peak>60);
    else CHECK(assist?(count>fps/3&&peak>70&&retreat>.15f):(!count&&!peak&&retreat<.05f));
    CHECK(miss<.0005f);
    CHECK(continueShot(&p,&copy));
    CHECK(contains(copy.prior[1].notes,event==PREPARED_PUSH?L"提前绷紧":event==OBLIQUE_PUSH?L"斜侧":
        event==PARTNER_PUSH?L"推了":event==PARTNER_PULL?L"衣袖":
        event==OFF_AXIS_HIT?L"撞进":assist?L"扶住":L"自己跨步"));
    copy=p;copy.routes[2].brace.event=PREPARED_PUSH+1;CHECK(!validProject(&copy));
    copy=p;copy.routes[2].brace.mirror=2;CHECK(!validProject(&copy));
    copy=p;copy.routes[2].brace.assist=2;CHECK(!validProject(&copy));
    copy=p;copy.routes[2].brace.slick=2;CHECK(!validProject(&copy));
    copy=p;copy.routes[2].brace.assist=0;copy.routes[2].brace.slick=1;CHECK(!validProject(&copy));
    copy=p;copy.obj[1].base.position.y+=1;CHECK(!validProject(&copy));
    copy=p;insertObject(&copy,BOX,turn(vec(0,.43f,0),yaw));CHECK(!validProject(&copy));
    clearBeats(&copy);U32 before=digest(&copy,sizeof copy);
    CHECK(!planBrace(&copy,0,0,0,assist,NULL)&&digest(&copy,sizeof copy)==before);
    return 0;
}
static int checkTeam(int fps,float angle,BOOL challenge){
    static StudyPose study;
    setup(&p,0);p.fps=fps;
    insertObject(&p,ACTOR,turn(vec(-1,0,0),angle));
    p.obj[0].appearance=0;p.obj[0].base.angle=angle;
    CHECK(addCarrySet(&p,0,0));
    p.obj[3].base.pose=20;p.obj[3].appearance=1;
    int helper=insertObject(&p,ACTOR,turn(vec(2,-1,0),angle));
    p.obj[helper].appearance=1;p.obj[helper].base.angle=65+angle;
    if(fps!=24){
        p.profiles[helper].shape.height=fps==25?150:205;
        p.profiles[helper].shape.build=fps==25?80:120;
    }
    CHECK(planHaul(&p,0,0,0,0,NULL)&&respondToDrop(&p,helper));
    WCHAR error[220]={0};
    int at=p.frames;
    if(!planTeam(&p,0,0,0,at,challenge,error)){
        logLine(error);logLine(L"\r\n");return 1;
    }
    CHECK(validProject(&p)&&p.drama.count==5);
    const Beat *b=p.drama.beats+4;
    const Route *r=p.routes+4;
    CHECK(b->action==TEAM_LIFT&&r->team.peer==p.obj[helper].id);
    Vec prev[2][2]={0};
    BOOL planted[2][2]={0};
    int contact=0;
    float closest=1;
    int nearFrame=0;
    for(int f=b->first;f<=b->last;f++){
        Vec box=stagePose(&p,p.obj+3,f,NULL).position;
        for(int k=0;k<2;k++){
            int i=k?helper:0;
            Pose a=stagePose(&p,p.obj+i,f,NULL);
            Rig rig={0};rig.cs=1;rig.shape=&p.profiles[i].shape;rig.action=b;rig.route=r;
            rig.expression=expressionAt(&p,i,f,a,b);
            capturePose(&rig,p.obj+i,a,f,fps,&study);
            const LoadPose *q=&study.motion.load;
            CHECK(sharedGrip(q)&&q->partner==k&&nearPoint(box,add(a.position,turn(q->prop,a.angle)),.0002f));
            for(int hand=0;hand<2;hand++){
                Vec wrist=study.arm[hand].wrist;
                Vec target=loadWrist(q,hand?1:-1);
                if(q->reach>=.99999f&&!nearPoint(wrist,target,.0002f)){
                    WCHAR msg[96];Vec diff=sub(wrist,target);
                    wsprintfW(msg,L"Team wrist %d hand %d frame %d, miss %d um\r\n",k,hand,f-b->first,(int)(1e6f*root(dot(diff,diff))));
                    logLine(msg);return 1;
                }
                if(q->force>1){CHECK(q->reach>.999f);contact++;}
                if(q->reach==1)CHECK(teamContact(q,hand?1:-1,wrist,study.arm[hand].elbow));
                const LegPose *leg=&study.motion.leg[hand];
                Vec elbow=study.arm[hand].elbow,forearm=sub(wrist,elbow),v=sub(leg->knee,elbow);
                Vec gap=sub(v,mul(forearm,clamp(dot(v,forearm)/dot(forearm,forearm),0,1)));
                if(dot(gap,gap)<closest){closest=dot(gap,gap);nearFrame=f-b->first;}
                Vec foot=add(a.position,turn(leg->sole,a.angle));
                if(planted[k][hand]&&leg->flight==0)CHECK(nearPoint(foot,prev[k][hand],.0002f));
                planted[k][hand]=leg->flight==0;prev[k][hand]=foot;
            }
            CHECK(planted[k][0]||planted[k][1]);
        }
    }
    WCHAR note[96];wsprintfW(note,L"Team kneecap to forearm minimum %d mm at %d\r\n",(int)(1000*root(closest)),nearFrame);logLine(note);
    CHECK(closest>.11f*.11f);
    CHECK(contact>10*fps&&continueShot(&p,&copy));
    CHECK(nearPoint(copy.obj[3].base.position,add(r->team.end,vec(0,0,.8f)),.0001f));
    CHECK(contains(copy.prior[helper].notes,L"合力")&&contains(copy.prior[0].notes,L"合力"));
    copy=p;copy.routes[4].team.peer=b->actor;CHECK(!validProject(&copy));
    copy=p;copy.routes[4].team.mass=1;CHECK(!validProject(&copy));
    copy=p;insertObject(&copy,BOX,b->to.position);CHECK(!validProject(&copy));
    logLine(L"Team pickup, paired wrists, planted feet, load transfer and shot continuity PASS\r\n");
    return 0;
}
static int checkTandem(int fps,float yaw,int wet,int stride,int strategy){
    static StudyPose study;
    static Observation seen;
    static WCHAR request[REQUEST_CHARS];
    setup(&p,0);p.fps=fps;p.frames=p.cut=p.fog=p.night=1;
    for(int i=0;i<2;i++){
        insertObject(&p,ACTOR,turn(vec(-1,i?TEAM_STAND:-TEAM_STAND,0),yaw));
        p.obj[i].appearance=i;p.obj[i].base.angle=yaw+180*i;
    }
    insertObject(&p,CARGO,turn(vec(-1,0,0),yaw));p.obj[2].base.pose=24;
    insertObject(&p,WORKBENCH,turn(vec(1.2f,0,0),yaw));
    p.obj[2].base.angle=p.obj[3].base.angle=yaw;
    for(int i=0;i<2;i++){
        int patch=insertObject(&p,GROUND,turn(vec(.22f*(stride-4),i?.73f:-.61f,0),yaw));
        p.obj[patch].appearance=(wet>>i)&1;
        p.obj[patch].size=vec(.28f,.53f,1);p.obj[patch].base.angle=yaw+11;
    }
    if(wet<2){
        // Play the same invitation with a more conservative answer. A
        // verbal preference cannot make the box stop on a dry route.
        copy=p;
        Decision invite={.action=OFFER_LIFT,.target=3,.line=L"一起搬吗？",.reaction={.next=1}};
        Decision careful;
        CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"pair_lift_safe\\\",\\\"target\\\":3,\\\"line\\\":\\\"打滑就先放下。\\\",\\\"memory\\\":\\\"担心地面太滑\\\"}\"}}]}",&careful));
        observeScene(&copy,0,0,&seen);CHECK(!planBeat(&copy,&seen,&careful));
        CHECK(makeRequest(&copy,&seen,L"test",request));
        CHECK(!!contains(request,L"\\\"wet_floor\\\":true")==wet);
        observeScene(&copy,1,0,&seen);CHECK(planBeat(&copy,&seen,&invite));
        observeScene(&copy,0,copy.drama.beats[0].last+1,&seen);
        CHECK(planBeat(&copy,&seen,&careful)&&validProject(&copy));
        CHECK(copy.drama.count==4&&copy.routes[3].team.strategy==TEAM_CAUTIOUS);
        CHECK(copy.routes[3].team.crossing.lower==wet);
        observeScene(&copy,1,copy.frames,&seen);
        CHECK(makeRequest(&copy,&seen,L"test",request)&&!contains(request,L"担心地面太滑"));
        CHECK(contains(request,wet?L"\\\"bench_id\\\":0":L"\\\"delivered\\\":true"));
    }
    WCHAR msg[224]={0};
    if(!planTeam(&p,0,0,0,0,strategy,msg)){logLine(msg);return 1;}
    const Beat *b=p.drama.beats+2;
    const Route *r=p.routes+2;
    const TeamLift *t=&r->team;
    CHECK(validProject(&p)&&t->crossing.stride==(wet?stride:0));
    CHECK(t->crossing.lower==(wet==3||(wet&&strategy==TEAM_CAUTIOUS)));
    BOOL planted[2][2]={0};
    Vec previous[2][2]={0};
    float slip[2]={0},pull[2]={0},closest=1,worst=0;
    for(int f=b->first;f<=b->last;f++){
        float u=beatPhase(b,f);
        TeamState q=teamSample(t,u);
        Vec box=placedCargo(&p,p.obj+2,f).position;
        CHECK(q.bottom>=-.0001f&&q.angle>=-.32f&&q.angle<=.32f);
        for(int i=0;i<2;i++){
            Pose a=stagePose(&p,p.obj+i,f,NULL);
            Rig rig={0};rig.cs=1;rig.shape=&p.profiles[i].shape;rig.action=b;rig.route=r;
            rig.expression=expressionAt(&p,i,f,a,b);
            capturePose(&rig,p.obj+i,a,f,fps,&study);
            const LoadPose *load=&study.motion.load;
            const Carrier *c=q.motion.carrier+i;
            CHECK(c->slide>=slip[i]&&c->slide<.25f);slip[i]=c->slide;
            if(c->pull>pull[i])pull[i]=c->pull;
            CHECK(nearPoint(box,add(a.position,turn(load->prop,a.angle)),.0002f));
            for(int j=0;j<2;j++){
                const LegPose *leg=study.motion.leg+j;
                Vec foot=add(a.position,turn(leg->sole,a.angle));
                if(planted[i][j]&&leg->flight==0){
                    BOOL sliding=(wet&(1<<i))&&j!=i&&c->slide>0&&u*t->seconds<t->crossing.onset+.30f;
                    CHECK(nearPoint(foot,previous[i][j],sliding?.04f:.0002f));
                }
                planted[i][j]=leg->flight==0;previous[i][j]=foot;
                if(load->reach<.99999f)continue;
                Vec wrist=study.arm[j].wrist,elbow=study.arm[j].elbow;
                if(load->reach==1)CHECK(teamContact(load,j?1:-1,wrist,elbow));
                Vec miss=sub(wrist,loadWrist(load,j?1:-1));
                if(dot(miss,miss)>worst)worst=dot(miss,miss);
                Vec fore=sub(wrist,elbow),v=sub(leg->knee,elbow);
                Vec d=sub(v,mul(fore,clamp(dot(v,fore)/dot(fore,fore),0,1)));
                if(dot(d,d)<closest)closest=dot(d,d);
            }
            CHECK(planted[i][0]||planted[i][1]);
        }
    }
    wsprintfW(msg,L"Tandem %d fps wet %d stride %d, slide %d/%d mm, pull %d/%d N, wrist %d um, knee %d mm\r\n",
        fps,wet,stride,(int)(1000*slip[0]),(int)(1000*slip[1]),(int)pull[0],(int)pull[1],
        (int)(1e6f*root(worst)),(int)(1000*root(closest)));logLine(msg);
    CHECK(worst<.0002f*.0002f&&closest>.11f*.11f);
    for(int i=0;i<2;i++)CHECK((wet&(1<<i))?slip[i]>.045f:slip[i]==0);
    if(wet==1||wet==2)CHECK(pull[wet==1]>55);
    CHECK(continueShot(&p,&copy));
    Vec end=t->crossing.lower?teamCenter(t,(float)(stride+1)/teamStrides(t)):add(t->end,vec(0,0,.8f));
    CHECK(nearPoint(copy.obj[2].base.position,end,.0001f));
    if(wet){
        CHECK(contains(copy.prior[0].notes,t->crossing.lower?L"放回地面":L"补步"));
        if(t->crossing.lower){
            CHECK(!benchOccupied(&copy,t->end,0));
            CHECK(planTeam(&copy,0,0,0,0,TEAM_NORMAL,msg)&&validProject(&copy));
            CHECK(nearPoint(copy.routes[2].team.start,end,.0001f)&&!copy.routes[2].team.crossing.stride);
            CHECK(nearPoint(placedCargo(&copy,copy.obj+2,copy.frames-1).position,add(t->end,vec(0,0,.8f)),.0001f));
        }
        observeScene(&p,1,p.frames,&seen);CHECK(makeRequest(&p,&seen,L"test",request));
        CHECK(contains(request,t->crossing.lower?L"\\\"delivered\\\":false":L"\\\"recovered\\\":true"));
        copy=p;copy.routes[2].team.crossing.lower^=1;CHECK(!validProject(&copy));
        copy=p;copy.routes[2].team.crossing.speed+=.01f;CHECK(!validProject(&copy));
        copy=p;copy.obj[4].appearance=copy.obj[5].appearance=0;CHECK(!validProject(&copy));
        copy=p;int block=insertObject(&copy,BOX,teamCenter(t,(stride+.5f)/teamStrides(t)));
        copy.obj[block].size=vec(.12f,.12f,.6f);CHECK(!validProject(&copy));
    }
    return 0;
}
static int checkCrossing(int fps,float yaw,float gap){
    static StudyPose solved,raw;
    setup(&p,0);p.fps=fps;p.frames=p.cut=p.fog=p.night=fps*3+1;
    for(int i=0;i<2;i++){
        float side=i?1.f:-1.f;
        Pose a={turn(vec(gap*.5f*side,1.12f*side,0),yaw),yaw+180*i};
        Pose b={turn(vec(gap*.5f*side,-1.12f*side,0),yaw),a.angle};
        int k=insertObject(&p,ACTOR,a.position);
        Object *o=p.obj+k;o->appearance=i;o->base=a;o->walk=1;
        CHECK(setKey(o->keys,&o->count,0,a,0)>=0&&setKey(o->keys,&o->count,p.frames-1,b,0)>=0);
    }
    CHECK(validProject(&p));
    int touched=0,sweeps=0,shifted=0;
    float before=0,after=0,peak[2]={0},speed=0,drift=0;
    Vec prev[2][2]={0};
    for(int f=0;f<p.frames;f++){
        ContactFrame *solution=solveContacts(&p,f);
        const ContactReport *r=&solution->report;
        if(r->pair)touched++;
        sweeps+=r->sweeps;
        if(dot(solution->actor[0].shift,solution->actor[0].shift)>.000001f)shifted++;
        if(r->pairBefore>before)before=r->pairBefore;
        if(r->pairAfter>after)after=r->pairAfter;
        for(int i=0;i<2;i++){
            static Rig rig;
            static Object body;
            Pose a=stagePose(&p,p.obj+i,f,&body);
            rig=(Rig){.cs=1,.shape=&p.profiles[i].shape};
            authoredCues(&rig,&p,i,&body,a,f);
            capturePose(&rig,&body,a,f,p.fps,&raw);
            rig.correction=solution->actor[i];
            capturePose(&rig,&body,a,f,p.fps,&solved);
            for(int j=0;j<2;j++){
                const ArmJoints *arm=solved.arm+j;
                const LegPose *leg=solved.motion.leg+j;
                CHECK(nearPoint(leg->sole,raw.motion.leg[j].sole,.00001f));
                Vec lengths[]={sub(arm->elbow,arm->shoulder),sub(arm->wrist,arm->elbow),
                    sub(leg->hip,leg->knee),sub(leg->knee,leg->ankle)};
                const float expected[]={.316f,.271f,.455f,.455f};
                for(int k=0;k<4;k++){
                    Vec v=lengths[k];v.z/=solved.height;
                    float error=root(dot(v,v))-expected[k];
                    if(error*error>drift)drift=error*error;
                }
                Vec d=sub(arm->wrist,raw.arm[j].wrist);
                if(dot(d,d)>peak[i])peak[i]=dot(d,d);
                Vec move=sub(d,prev[i][j]);prev[i][j]=d;
                if(dot(move,move)>speed)speed=dot(move,move);
            }
        }
        if(f==p.frames/2){
            copy=p;
            Object swap=copy.obj[1];copy.obj[1]=copy.obj[0];copy.obj[0]=swap;
            ContactFrame *other=solveContacts(&copy,f);
            CHECK(nearPoint(solution->actor[0].elbow[1],other->actor[1].elbow[1],.0001f));
            release(other);
        }
        release(solution);
    }
    WCHAR msg[140];
    wsprintfW(msg,L"Crossing %d fps %d mm: %d frames %d sweeps, overlap %d -> %d mm, wrist %d/%d mm, step %d mm, drift %d um\r\n",
        fps,(int)(gap*1000),touched,sweeps,(int)(1000*before),(int)(1000*after),
        (int)(root(peak[0])*1000),(int)(root(peak[1])*1000),(int)(root(speed)*1000),(int)(root(drift)*1e6f));
    logLine(msg);
    CHECK(drift<.00005f*.00005f&&speed<.025f*.025f);
    if(gap<.55f){
        CHECK(before>.03f&&after<.001f&&touched>0&&shifted>touched);
        CHECK(peak[0]>.02f*.02f&&peak[1]>.02f*.02f);
    }else CHECK(!touched&&!shifted&&after==0);
    return 0;
}
static int checkRestingContact(void){
    setup(&p,0);
    for(int i=0;i<2;i++){
        int k=insertObject(&p,ACTOR,vec(.489f*i,0,0));
        p.obj[k].appearance=0;
    }
    ContactFrame *rest=solveContacts(&p,0);
    CHECK(rest->report.pair&&rest->report.pairBefore>.01f&&rest->report.pairAfter<.001f);
    CHECK(rest->actor[0].arms&&rest->actor[1].arms);
    CHECK(rest->pressure[0].count&&rest->pressure[1].count);
    const PressureSite *skin=rest->pressure[0].site;
    Vec point=skin->centre,normal=mul(skin->inward,-1);
    compressSurface(rest->pressure,&point,&normal);
    CHECK(dot(sub(point,skin->centre),skin->inward)>.0001f);
    CHECK(!dot(rest->pressure[0].impulse,rest->pressure[0].impulse));
    U32 hash=digest(rest,sizeof *rest);
    release(rest);
    ContactFrame *last=solveContacts(&p,10);
    release(last);
    rest=solveContacts(&p,0);
    CHECK(digest(rest,sizeof *rest)==hash);release(rest);
    // An oblique impact in a symmetric out-and-back run has no net path
    // for the avoidance predictor. Its reaction comes from the collision.
    Object *other=p.obj+1;
    Pose away={vec(.535f,-.012f,0)};
    CHECK(setKey(other->keys,&other->count,0,away,0)>=0);
    CHECK(setKey(other->keys,&other->count,1,other->base,0)>=0);
    CHECK(setKey(other->keys,&other->count,2,away,0)>=0);
    ContactFrame *impact=solveContacts(&p,1);
    Vec j=impact->pressure[1].impulse;
    CHECK(dot(j,j)>.01f&&j.x>0&&j.y<0);
    CHECK(nearPoint(add(j,impact->pressure[0].impulse),vec(0,0,0),.00001f));
    Vec spin=add(impact->pressure[0].angularImpulse,impact->pressure[1].angularImpulse);
    Vec orbit=cross(other->base.position,j);
    CHECK(nearPoint(add(spin,orbit),vec(0,0,0),.00001f));
    CHECK(impact->actor[0].yaw||impact->actor[1].yaw);
    CHECK(impact->actor[0].roll||impact->actor[1].roll);
    CHECK(impact->actor[0].pitch||impact->actor[1].pitch);
    CHECK(impact->pressure[0].count&&impact->pressure[1].count);
    CHECK(dot(impact->actor[0].shift,impact->actor[0].shift)>0);
    release(impact);
    ContactFrame *follow=solveContacts(&p,2);
    CHECK(follow->actor[0].yaw||follow->actor[1].yaw);
    U32 signature=digest(follow,sizeof *follow);
    release(follow);
    release(solveContacts(&p,0));
    follow=solveContacts(&p,2);
    CHECK(digest(follow,sizeof *follow)==signature);
    release(follow);
    other->count=0;
    // A held key is an instantaneous edit, not a path through the actor.
    CHECK(setKey(other->keys,&other->count,0,(Pose){vec(-1,0,0)},1)>=0);
    CHECK(setKey(other->keys,&other->count,12,(Pose){vec(1,0,0)},0)>=0);
    ContactFrame *cut=solveContacts(&p,12);
    CHECK(!cut->report.pair&&!cut->report.pairAfter);
    CHECK(!dot(cut->pressure[0].impulse,cut->pressure[0].impulse));
    CHECK(!cut->actor[1].yaw&&!cut->actor[1].pitch&&!cut->actor[1].roll);
    CHECK(!cut->actor[0].legs&&!cut->actor[1].legs);
    CHECK(!dot(cut->actor[0].shift,cut->actor[0].shift)&&!dot(cut->actor[1].shift,cut->actor[1].shift));
    release(cut);
    return 0;
}
static int checkProtection(int fps,float yaw,int mask,BOOL solo,int tall,int shortCm){
    static StudyPose pose[2];
    static Observation seen;
    static WCHAR request[REQUEST_CHARS];
    setup(&p,0);p.fps=fps;p.frames=p.cut=p.fog=p.night=1;
    for(int i=0;i<2;i++){
        insertObject(&p,ACTOR,turn(vec(1,i?TEAM_STAND:-TEAM_STAND,0),yaw));
        p.obj[i].appearance=i;p.obj[i].base.angle=yaw+i*180;
        p.profiles[i].shape.height=i?shortCm:tall;
    }
    insertObject(&p,CARGO,turn(vec(1,0,0),yaw));p.obj[2].base.pose=24;
    insertObject(&p,WORKBENCH,turn(vec(-1.2f,0,0),yaw));
    p.obj[2].base.angle=p.obj[3].base.angle=yaw;
    for(int i=0;i<2;i++){
        BOOL longPatch=(mask>>i)&1;
        int k=insertObject(&p,GROUND,turn(vec(longPatch?-.11f:0,i?.62f:-.71f,0),yaw));
        p.obj[k].appearance=1;p.obj[k].base.angle=yaw;
        p.obj[k].size=vec(longPatch?.5f:.28f,.53f,1);
    }
    WCHAR msg[224]={0};
    int mode=solo?TEAM_INDEPENDENT:TEAM_NORMAL;
    if(solo){
        copy=p;
        Decision invite={.action=OFFER_LIFT,.target=3,.line=L"一起搬吗？",.reaction={.next=1}},answer;
        CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"pair_lift_self\\\",\\\"target\\\":3,\\\"line\\\":\\\"放稳后各自起身。\\\",\\\"memory\\\":\\\"担心牵连她\\\"}\"}}]}",&answer));
        observeScene(&copy,0,0,&seen);CHECK(!planBeat(&copy,&seen,&answer));
        observeScene(&copy,1,0,&seen);CHECK(planBeat(&copy,&seen,&invite));
        observeScene(&copy,0,copy.drama.beats[0].last+1,&seen);
        CHECK(planBeat(&copy,&seen,&answer)&&validProject(&copy));
        CHECK(copy.routes[3].team.strategy==mode&&copy.routes[3].team.crossing.knees==mask);
        observeScene(&copy,1,copy.frames,&seen);
        CHECK(makeRequest(&copy,&seen,L"test",request)&&!contains(request,L"担心牵连她"));
    }
    if(!planTeam(&p,0,0,0,0,mode,msg)){logLine(msg);return 1;}
    const Beat *b=p.drama.beats+2;
    const Route *r=p.routes+2;
    const TeamLift *t=&r->team;
    CHECK(t->crossing.knees==mask&&t->crossing.lower&&validProject(&p));
    int floor=0,held=0,knee=0;
    Vec prev[2][2][2]={0};
    float fastest[2]={0};int peak[2]={0};
    float totalBefore=0,totalAfter=0,worstBefore=0,worstAfter=0;
    BOOL previous=FALSE;
    float worst=0,pair=0,low=0,high=0,minToe=0;
    for(int f=b->first;f<=b->last;f++){
        float phase=beatPhase(b,f);
        TeamState q=teamSample(t,phase);
        if(!q.motion.settled)continue;
        ContactFrame *all=solveContacts(&p,f);
        totalBefore+=all->report.selfBefore;totalAfter+=all->report.selfAfter;
        if(all->report.selfBefore>worstBefore)worstBefore=all->report.selfBefore;
        if(all->report.selfAfter>worstAfter)worstAfter=all->report.selfAfter;
        release(all);
        CHECK(q.support>0&&q.bottom==0&&q.force[0]+q.force[1]==0);
        Vec contact[2]={0};
        float net=0;
        for(int i=0;i<2;i++){
            Pose a=stagePose(&p,p.obj+i,f,NULL);
            Rig rig={.cs=1,.shape=&p.profiles[i].shape};
            actorCues(&rig,&p,i,p.obj+i,a,f);
            StudyPose *sampled=pose+i;
            capturePose(&rig,p.obj+i,a,f,p.fps,sampled);
            const LoadPose *load=&sampled->motion.load;
            const Protection *g=&load->protect;
            int side=g->side>0;
            CHECK(g->side&&(g->down==((mask>>i)&1))&&g->feet>=0);
            for(int hand=0;hand<2;hand++){
                Vec joints[]={sampled->arm[hand].elbow,sampled->arm[hand].wrist};
                for(int j=0;j<2;j++){
                    Vec d=sub(joints[j],prev[i][hand][j]);
                    if(previous&&dot(d,d)>fastest[j]){fastest[j]=dot(d,d);peak[j]=f;}
                    prev[i][hand][j]=joints[j];
                }
            }
            float residual=g->feet+g->shared+g->kneeForce+g->palmForce-2.95f*t->capacity[i]*9.81f;
            CHECK(residual*residual<.001f);net+=g->shared;
            if(g->down){
                const LegPose *leg=&sampled->motion.leg[side];
                float gap=leg->knee.z-.059f*sampled->width*sampled->height;
                float toe=leg->sole.z+.201f*sampled->width*sine(leg->pitch)*sampled->height;
                if(gap<low)low=gap;
                if(toe<minToe)minToe=toe;
                if(g->kneeForce>0){
                    if(gap>high)high=gap;
                    knee++;CHECK(g->kneel==1);
                }
                if(g->palmForce>0){
                    const ContactPatch *palm=sampled->patch+side;
                    Vec d=sub(palm->point,vec(.405f*g->side,.307f,0));
                    if(dot(d,d)>worst)worst=dot(d,d);
                    CHECK(g->plant==1&&load->grip==0);floor++;
                    for(int aPad=0;aPad<4;aPad++)for(int j=0;j<3;j++){
                        float h=palm->pads[aPad][j].z-(j==2?.0076f:.0089f);
                        if(h*h>worst)worst=h*h;
                    }
                }
            }
            if(g->shared!=0){
                CHECK(g->join==1&&load->grip==0);
                contact[i]=add(a.position,turn(sampled->patch[1-side].point,a.angle));
            }
            if(f==b->last)CHECK(!g->join&&!g->kneel&&!g->plant&&!g->shared);
        }
        CHECK(net==0);
        previous=TRUE;
        if(pose[0].motion.load.protect.shared){
            Vec diff=sub(contact[0],contact[1]);held++;
            if(dot(diff,diff)>pair)pair=dot(diff,diff);
        }
    }
    wsprintfW(msg,L"Protect %d/%d mask %d solo %d, support frames %d/%d/%d, um palm %d link %d knee %d..%d toe %d\r\n",
        tall,shortCm,mask,solo,floor,knee,held,(int)(1e6f*root(worst)),(int)(1e6f*root(pair)),
        (int)(low*1e6f),(int)(high*1e6f),(int)(minToe*1e6f));logLine(msg);
    CHECK(floor>fps/2&&knee>fps/2&&((held>0)==(mask!=3&&!solo)));
    wsprintfW(msg,L"Self overlap mm peak %d -> %d, total %d -> %d\r\n",
        (int)(1000*worstBefore),(int)(1000*worstAfter),(int)(1000*totalBefore),(int)(1000*totalAfter));logLine(msg);
    CHECK(worstBefore>.05f&&worstAfter<.012f&&totalAfter<.1f*totalBefore);
    wsprintfW(msg,L"Protect peak elbow %d mm at %d, wrist %d mm at %d\r\n",
        (int)(1000*root(fastest[0])),peak[0],(int)(1000*root(fastest[1])),peak[1]);logLine(msg);
    CHECK(fastest[0]*fps*fps<2.35f*2.35f&&fastest[1]*fps*fps<2.2f*2.2f);
    CHECK(worst<.0002f*.0002f&&pair<.0002f*.0002f&&low>-.005f&&high<.0002f&&minToe>-.0002f);
    observeScene(&p,1,p.frames,&seen);
    CHECK(makeRequest(&p,&seen,L"test",request)&&contains(request,L"\\\"back_on_feet\\\":true"));
    CHECK(contains(request,mask==3?L"\\\"knelt\\\":[1,2]":mask==1?L"\\\"knelt\\\":[1]":L"\\\"knelt\\\":[2]"));
    CHECK(contains(request,!held?L"\\\"helped_by\\\":0":mask==1?L"\\\"helped_by\\\":2":L"\\\"helped_by\\\":1"));
    CHECK(contains(request,L"\\\"delivered\\\":false")&&contains(request,L"\\\"bench_id\\\":0"));
    CHECK(continueShot(&p,&copy)&&nearPoint(copy.obj[2].base.position,teamBase(t,1),.0001f));
    for(int i=0;i<2;i++){
        CHECK(contains(copy.prior[i].notes,held?L"托住":mask==3?L"各自起身":L"自己起身"));
        CHECK(nearPoint(copy.obj[i].base.position,teamActor(b,r,p.obj[i].id,1).position,.0001f));
    }
    copy=p;copy.routes[2].team.crossing.knees^=1;CHECK(!validProject(&copy));
    copy=p;copy.obj[mask==2?5:4].appearance=0;CHECK(!validProject(&copy));
    if(mask==3){
        // Previous EHP5 recordings could include the same long wet
        // patches but ended after the set-down, with no new contact beat.
        copy=p;
        Beat *old=copy.drama.beats+2;
        TeamLift *lift=&copy.routes[2].team;
        lift->crossing.knees=0;
        lift->seconds=teamDuration(lift,fps);
        old->last=old->first+(int)(lift->seconds*fps+.5f);
        copy.frames=copy.cut=copy.fog=copy.night=old->last+1;
        CHECK(validProject(&copy)&&!teamSample(lift,1).motion.knees);
        CHECK(saveProject(L"Legacy-wet.ehp",&copy)&&loadProject(L"Legacy-wet.ehp",&copy));
        CHECK(validProject(&copy)&&copy.frames<p.frames&&nearPoint(teamBase(lift,1),teamBase(t,1),.0001f));
        copy.obj[4].appearance=0;CHECK(!validProject(&copy));
    }
    copy=p;int obstacle=insertObject(&copy,BOX,turn(vec(.29f,-1.07f,0),yaw));
    copy.obj[obstacle].size=vec(.05f,.05f,.35f);CHECK(!validProject(&copy));
    return 0;
}
static int checkWitness(void){
    static Observation seen;
    static WCHAR request[REQUEST_CHARS];
    setup(&p,0);insertObject(&p,ACTOR,vec(-1,0,0));p.obj[0].appearance=0;
    CHECK(addCarrySet(&p,0,0));
    p.obj[3].base.pose=20;p.obj[3].appearance=1;
    int i=insertObject(&p,ACTOR,vec(2,-1,0));p.obj[i].base.angle=65;
    CHECK(planHaul(&p,0,0,0,0,NULL)&&validProject(&p));
    CHECK(!respondToDrop(&p,0));
    copy=p;copy.obj[i].base.angle=-90;
    CHECK(!respondToDrop(&copy,i));
    int j=insertObject(&copy,BOX,vec(1,-.31f,0));
    copy.obj[i].base.angle=65;copy.obj[j].size=vec(.2f,1,2);
    CHECK(!respondToDrop(&copy,i));
    observeScene(&copy,i,copy.frames,&seen);CHECK(makeRequest(&copy,&seen,L"test",request));
    CHECK(!contains(request,L"\\\"grip_result\\\":\\\"dropped\\\""));
    observeScene(&p,i,p.frames,&seen);CHECK(makeRequest(&p,&seen,L"test",request));
    CHECK(contains(request,L"\\\"grip_result\\\":\\\"dropped\\\"")&&contains(request,L"\\\"bench_id\\\":0"));
    copy=p;copy.obj[i].base.position=vec(4,-1,0);
    CHECK(respondToDrop(&copy,i)&&copy.drama.beats[1].action==FACE_ACTOR);
    CHECK(respondToDrop(&p,i)&&p.drama.beats[1].action==APPROACH&&validProject(&p));
    int when=p.drama.beats[1].first+p.fps;
    CHECK(focusYaw(&p,0,when,stagePose(&p,p.obj,when,NULL))<-.35f);
    int impact=(int)((testStart(p.routes)+p.routes[0].cushion-1+.51f)*p.fps);
    Expression onlooker=expressionAt(&p,i,impact,p.obj[i].base,p.drama.beats);
    CHECK(onlooker.pitch<-.25f);
    CHECK(!respondToDrop(&p,i)&&continueShot(&p,&copy));
    CHECK(contains(copy.prior[i].notes,L"失手")&&contains(copy.prior[i].notes,L"我看到箱子掉了"));
    // The helper can invite but cannot script a second actor's response.
    Decision offer,accept;
    CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"offer_lift\\\",\\\"target\\\":4,\\\"next\\\":1,\\\"line\\\":\\\"一起抬吗？\\\",\\\"memory\\\":\\\"我想帮忙\\\"}\"}}]}",&offer));
    CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"pair_lift\\\",\\\"target\\\":4,\\\"line\\\":\\\"好，一起。\\\",\\\"memory\\\":\\\"接受帮助\\\"}\"}}]}",&accept));
    observeScene(&copy,0,0,&seen);
    CHECK(!planBeat(&copy,&seen,&accept));
    observeScene(&copy,i,0,&seen);
    CHECK(planBeat(&copy,&seen,&offer)&&validProject(&copy));
    int reply=copy.drama.beats[0].last+1;
    observeScene(&copy,i,reply,&seen);
    CHECK(!teamInvitation(&copy,&seen,4)&&!planBeat(&copy,&seen,&accept));
    observeScene(&copy,0,reply,&seen);
    CHECK(makeRequest(&copy,&seen,L"test",request)&&contains(request,L"\\\"invited_by\\\":5"));
    p=copy;
    Decision decline={0};
    CHECK(planBeat(&p,&seen,&decline)&&p.drama.count==2);
    observeScene(&p,0,p.drama.beats[1].last+1,&seen);
    CHECK(!planBeat(&p,&seen,&accept)&&p.drama.count==2);
    observeScene(&copy,0,reply,&seen);
    CHECK(planBeat(&copy,&seen,&accept)&&copy.drama.count==4&&validProject(&copy));
    observeScene(&copy,i,copy.frames,&seen);
    CHECK(makeRequest(&copy,&seen,L"test",request)&&contains(request,L"\\\"partner\\\":5")&&
          contains(request,L"\\\"delivered\\\":true"));
    CHECK(!contains(request,L"接受帮助")&&!teamInvitation(&copy,&seen,4));
    logLine(L"Team invitation, acceptance, refusal, private memory and delivery context PASS\r\n");
    logLine(L"Witness view, occlusion, offline offer, live context and shot memory PASS\r\n");
    return 0;
}
static int checkHaul(void){
    static Observation seen;
    static WCHAR request[REQUEST_CHARS];
    CHECK(haulContacts(180,100,24,14)==0);
    CHECK(haulContacts(150,80,30,14)==0);
    CHECK(haulContacts(205,80,25,14)==0);
    CHECK(haulContacts(205,120,24,34)==0);
    CHECK(haulContacts(150,120,24,34)==0);
    CHECK(haulContacts(180,100,24,1)==0);
    setup(&p,0);insertObject(&p,ACTOR,vec(0,0,0));
    CHECK(addCarrySet(&p,0,0)&&!addCarrySet(&p,0,0));
    observeScene(&p,0,0,&seen);
    CHECK(makeRequest(&p,&seen,L"offline",request));
    CHECK(contains(request,L"\\\"mass_kg\\\":14")&&contains(request,L"\\\"can_haul\\\":true"));
    Decision d={0};
    CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"haul\\\",\\\"target\\\":4,\\\"line\\\":\\\"好。\\\",\\\"memory\\\":\\\"搬箱子\\\"}\"}}]}",&d));
    CHECK(d.action==HAUL&&planBeat(&p,&seen,&d)&&validProject(&p));
    int last=p.frames;
    observeScene(&p,0,last,&seen);
    CHECK(makeRequest(&p,&seen,L"offline",request)&&contains(request,L"\\\"delivered\\\":true"));
    CHECK(continueShot(&p,&copy)&&nearPoint(copy.obj[3].base.position,vec(2,.55f,.8f),.0001f));
    CHECK(contains(copy.prior[0].notes,L"搬到 3 号工作台"));
    CHECK(benchOccupied(&copy,copy.obj[2].base.position,0)&&!benchOccupied(&copy,copy.obj[1].base.position,0));
    CHECK(planHaul(&p,0,last,4,2,NULL)&&validProject(&p));
    CHECK(nearPoint(stagePose(&p,p.obj+3,last,NULL).position,vec(2,.55f,.8f),.0001f));
    CHECK(nearPoint(stagePose(&p,p.obj+3,p.frames,NULL).position,p.obj[3].base.position,.0001f));
    copy=p;copy.routes[1].carry.pickup=2;CHECK(!validProject(&copy));
    copy=p;copy.routes[0].count=9;CHECK(!validProject(&copy));
    copy=p;copy.routes[0].carry.seconds=0;CHECK(!validProject(&copy));
    copy=p;copy.fps=30;CHECK(!validProject(&copy));
    copy=p;copy.profiles[0].shape.height=150;CHECK(!validProject(&copy));
    copy=p;insertObject(&copy,COLUMN,vec(1,0,0));CHECK(!validProject(&copy));
    copy=p;removeObject(&copy,1);CHECK(!copy.drama.count&&validProject(&copy));
    U32 before=digest(&p,sizeof p);
    CHECK(!planHaul(&p,0,last,0,0,NULL)&&before==digest(&p,sizeof p));
    clearBeats(&p);
    int wall=insertObject(&p,BOX,vec(1,0,0));p.obj[wall].size=vec(.35f,12,3);
    before=digest(&p,sizeof p);
    CHECK(!planHaul(&p,0,0,4,3,NULL)&&before==digest(&p,sizeof p));
    Object *door=p.obj+wall;
    Pose parked=door->base;parked.position.x=6;
    setKey(door->keys,&door->count,0,parked,1);
    setKey(door->keys,&door->count,last,door->base,1);
    CHECK(planHaul(&p,0,0,4,3,NULL)&&p.drama.beats[0].last==last-1&&validProject(&p));
    door->keys[1].frame--;
    CHECK(!validProject(&p));
    setup(&p,0);insertObject(&p,ACTOR,vec(0,0,0));CHECK(addCarrySet(&p,0,0));
    int observer=insertObject(&p,ACTOR,vec(-3,0,0));
    int hidden=insertObject(&p,ACTOR,vec(-5,0,0));
    insertObject(&p,BOX,vec(-4,0,0));p.obj[p.count-1].size=vec(.3f,2,3);
    p.obj[3].base.pose=34;
    observeScene(&p,0,0,&seen);CHECK(planBeat(&p,&seen,&d));
    observeScene(&p,observer,p.frames,&seen);
    CHECK(makeRequest(&p,&seen,L"offline",request));
    CHECK(contains(request,L"\\\"delivered\\\":false")&&contains(request,L"\\\"bench_id\\\":2"));
    CHECK(continueShot(&p,&copy)&&contains(copy.prior[observer].notes,L"仍在 2 号工作台"));
    CHECK(!contains(copy.prior[hidden].notes,L"工作台"));
    logLine(L"Scene cargo, planted steps, hand contact, force limits, return trip and AI action PASS\r\n");
    return 0;
}
static BOOL scripted(Rehearsal *job,const WCHAR *request,WCHAR *response){
    int i=job->completed;
    if(i<0||i>=COUNT(sceneReplies)||!contains(request,L"visible")||contains(request,L"secret-token"))return FALSE;
    if(i==0&&(!contains(request,L"林夏")||contains(request,L"一直随身带着")||!contains(request,L"咖啡馆外")))return FALSE;
    if(i==1&&(!contains(request,L"那阵船笛")||contains(request,L"她也许还留着船钥匙")))return FALSE;
    if(i==2&&(!contains(request,L"她也许还留着船钥匙")||contains(request,L"他认出了船笛")))return FALSE;
    lstrcpyW(response,sceneReplies[i]);return TRUE;
}
static BOOL failedTurn(Rehearsal *job,const WCHAR *request,WCHAR *response){
    if(!job->completed)return scripted(job,request,response);
    lstrcpyW(response,L"{\"choices\":[]}");return TRUE;
}
static int checkDrama(BOOL movieDemo){
    static Rehearsal job;
    static Observation observation;
    static WCHAR request[REQUEST_CHARS];
    Decision choice={0};
    lstrcpyW(job.provider.endpoint,L"https://example.invalid/v1/chat/completions");
    lstrcpyW(job.provider.model,L"test");
    lstrcpyW(job.provider.token,L"secret-token");
    CHECK(validProvider(&job.provider));
    lstrcpyW(job.provider.endpoint,L"http://example.invalid/chat/completions");
    CHECK(!validProvider(&job.provider));
    lstrcpyW(job.provider.endpoint,L"https://user@example.invalid/chat/completions");
    CHECK(!validProvider(&job.provider));
    CHECK(!readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{}\"}}]}",&choice));
    CHECK(!readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"bad\\\"}\"}}]}",&choice));
    CHECK(readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"wait\\\",\\\"target\\\":0,\\\"line\\\":\\\"\\\\u8239\\\",\\\"memory\\\":\\\"\\\"}\"}}]}",&choice));
    CHECK(!lstrcmpW(choice.line,L"船"));
    CHECK(!readDecision(L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"wait\\\",\\\"action\\\":\\\"face\\\",\\\"target\\\":0,\\\"line\\\":\\\"abc\\\",\\\"memory\\\":\\\"\\\"}\"}}]}",&choice));
    setup(&p,1);
    int wall=insertObject(&p,BOX,vec(0,1,0));
    p.obj[wall].size=vec(2,.2f,3);
    observeScene(&p,1,0,&observation);
    for(int i=0;i<observation.count;i++)CHECK(observation.targets[i].id!=3);
    choice.action=APPROACH;choice.target=3;
    CHECK(!planBeat(&p,&observation,&choice)&&!p.drama.count);
    p.obj[wall].size.z=.55f;
    observeScene(&p,1,0,&observation);
    CHECK(planBeat(&p,&observation,&choice));
    // The low wall does not obstruct vision. The path must go around it.
    CHECK(p.routes[0].count>0&&p.drama.beats[0].to.position.y>.8f);
    for(int frame=0;frame<=47;frame++){
        Vec v=stagePose(&p,&p.obj[1],frame,NULL).position;
        CHECK(v.y<.61f||v.y>1.39f||v.x< -1.28f||v.x>1.28f);
    }
    setup(&p,1);
    job.project=p;job.rounds=4;job.index=1;
    CHECK(!rehearse(&job,failedTurn)&&job.completed==1&&p.drama.count==0);
    job.project=p;job.completed=0;job.error[0]=0;
    CHECK(rehearse(&job,scripted)&&job.completed==4);
    copy=job.project;
    // The recorded demo uses an offset camera for a two-shot.
    copy.cam[1].mode=OFFSET;copy.cam[1].offset=vec(1.77f,-3.55f,1.48f);
    copy.cam[1].fov=34;
    CHECK(copy.frames==192&&copy.drama.count==4&&validProject(&copy));
    CHECK(copy.drama.beats[0].to.position.y>1);
    CHECK(continueShot(&copy,&p));
    CHECK(contains(p.prior[1].notes,L"她也许还留着船钥匙")&&!contains(p.prior[2].notes,L"她也许还留着船钥匙"));
    CHECK(contains(p.prior[1].notes,L"你还听得出来"));
    observeScene(&p,2,0,&observation);
    CHECK(makeRequest(&p,&observation,L"test",request)&&!contains(request,L"她也许还留着船钥匙"));
    CHECK(p.night==0&&p.cut==0&&p.fog==0);
    CHECK(stagePose(&copy,&copy.obj[1],95,NULL).position.y==copy.drama.beats[0].to.position.y);
    CHECK(speakingAt(&copy,47)->actor==2&&speakingAt(&copy,48)->actor==3);
    CHECK(saveProject(L"Harbor-AI.ehp",&copy)&&loadProject(L"Harbor-AI.ehp",&p));
    CHECK(digest(&p,sizeof p)==digest(&copy,sizeof copy));
    render(&s,&p,66,1,640,360);
    U32 stamp=digest(s.pixels,640*360*4);
    render(&s,&p,140,1,640,360);
    render(&s,&p,66,1,640,360);
    CHECK(digest(s.pixels,640*360*4)==stamp);
    copy.drama.beats[1].line[0]=0;
    render(&s,&copy,66,1,640,360);
    CHECK(digest(s.pixels,640*360*4)!=stamp);
    copy=p;copy.drama.beats[1].first=10;
    CHECK(!validProject(&copy));
    copy=p;removeObject(&copy,1);
    CHECK(!copy.drama.count&&!lstrcmpW(copy.drama.roles[1].name,L"林夏"));
    copy=p;clearBeats(&copy);
    CHECK(stagePose(&copy,&copy.obj[1],119,NULL).position.y==6);
    lstrcpyW(copy.drama.direction,L"招呼\"老朋友\"，留意 \\ 号。");
    observeScene(&copy,1,0,&observation);
    CHECK(makeRequest(&copy,&observation,L"test",request));
    CHECK(contains(request,L"\\\\\\\"老朋友"));
    render(&s,&p,66,1,1280,720);
    CHECK(bitmap(L"Rehearsal.bmp",1280,720,s.pixels));
    if(movieDemo){
        U64 started=ticks();
        CHECK(openMovie(&movie,L"Harbor-AI.avi",&p,1920,1080));
        for(int i=0;i<p.frames;i++){
            render(&s,&p,i,i>=p.cut,1920,1080);
            if(i==66||i==155)CHECK(bitmap(i==66?L"AI-day.bmp":L"AI-night.bmp",1920,1080,s.pixels));
            CHECK(appendMovie(&movie,s.pixels));
        }
        CHECK(finishMovie(&movie)&&checkMovie(L"Harbor-AI.avi",1920,1080,24,192));
        WCHAR info[100];wsprintfW(info,L"AI replay 1080p 192 frames %u ms\r\n",(U32)(ticks()-started));logLine(info);
    }
    logLine(L"AI scene, model fixtures, memory isolation and offline playback PASS\r\n");
    return 0;
}
static const Target *observed(const Observation *obs,int id){
    for(int i=0;i<obs->count;i++)if(obs->targets[i].id==id)return &obs->targets[i];
    return NULL;
}
static BOOL cafeReply(Rehearsal *job,const WCHAR *request,WCHAR *response){
    static const WCHAR *const action[]={L"sit",L"sit",L"wait",L"stand"};
    static const int target[]={-4,-5,0,0};
    static const WCHAR *const lines[]={
        L"还记得这张桌子吗？",L"你以前总坐靠海的那边。",L"船修好以后，一起出海吧。",L"说定了。我去拿钥匙。"};
    int i=job->completed;
    if(!contains(request,L"can_sit")||!contains(request,L"座椅"))return FALSE;
    if(i==1&&!contains(request,L"\\\"occupied\\\":true"))return FALSE;
    if(i==2&&!contains(request,L"\\\"seat\\\":-4"))return FALSE;
    wsprintfW(response,L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"%s\\\",\\\"target\\\":%d,\\\"line\\\":\\\"%s\\\",\\\"memory\\\":\\\"%s\\\"}\"}}]}",
        action[i],target[i],lines[i],lines[i]);
    return TRUE;
}
static int checkCafe(BOOL exportVideo){
    static Rehearsal job;
    static Observation sight;
    Decision d={0};
    setup(&p,0);
    int one=insertObject(&p,ACTOR,vec(1,0,0));
    int two=insertObject(&p,ACTOR,vec(0,-1.25f,0));
    int index=insertObject(&p,CHAIR,vec(0,0,0));
    int chair=p.obj[index].id;
    p.obj[index].base.angle=90;
    d.action=SIT_DOWN;d.target=chair;
    observeScene(&p,one,0,&sight);
    CHECK(observed(&sight,chair)&&observed(&sight,chair)->canSit);
    CHECK(planBeat(&p,&sight,&d));
    CHECK(seatOwner(&p,chair,47)==p.obj[one].id&&stagePose(&p,&p.obj[one],47,NULL).angle==90);
    observeScene(&p,two,48,&sight);
    CHECK(observed(&sight,chair)->occupant==p.obj[one].id&&!observed(&sight,chair)->canSit);
    CHECK(!planBeat(&p,&sight,&d));
    observeScene(&p,one,48,&sight);
    d.action=APPROACH;d.target=p.obj[two].id;
    CHECK(!planBeat(&p,&sight,&d));
    d.action=STAND_UP;d.target=0;
    CHECK(planBeat(&p,&sight,&d));
    CHECK(!seatOwner(&p,chair,95)&&!sittingAt(&p,p.obj[one].id,95,NULL));
    observeScene(&p,two,96,&sight);
    CHECK(observed(&sight,chair)->canSit);
    d.action=SIT_DOWN;d.target=chair;
    CHECK(planBeat(&p,&sight,&d)&&validProject(&p));
    copy=p;copy.drama.beats[1].action=STAY;
    CHECK(!validProject(&copy));
    copy=p;copy.routes[1].count=VIA_POINTS+1;
    CHECK(!validProject(&copy));
    clearBeats(&p);
    CHECK(!seatOwner(&p,chair,143));
    p.obj[one].base.position=vec(6,0,0);
    observeScene(&p,one,0,&sight);
    CHECK(!observed(&sight,chair)->canSit&&!planBeat(&p,&sight,&d));

    setup(&p,1);
    p.obj[1].count=p.obj[1].walk=0;
    p.obj[1].base.position=vec(-1.41f,-2.66f,0);p.obj[1].base.angle=52;
    p.obj[2].base.position=vec(-1.37f,-.94f,0);p.obj[2].base.angle=136;
    p.frames=192;p.cut=96;p.night=p.fog=MAX_FRAMES;
    p.cam[0].eye=vec(1.77f,-1.8f,1.37f);p.cam[0].yaw=90;p.cam[0].pitch=-7.6f;p.cam[0].fov=38;
    p.cam[1]=p.cam[0];p.cam[1].eye=vec(.82f,-1.35f,1.19f);p.cam[1].yaw=97;
    p.cam[1].pitch=-6.5f;p.cam[1].fov=35;
    lstrcpyW(p.drama.direction,L"兄妹回到童年常去的海边咖啡馆。两个人在同一张桌子两侧找空座，聊一次出海的约定。林舟先坐下，最后林夏起身去拿船钥匙。");
    CHECK(saveProject(L"Cafe-stage.ehp",&p));
    job.project=p;job.rounds=4;job.index=1;
    lstrcpyW(job.provider.model,L"fixture");
    CHECK(rehearse(&job,cafeReply));
    CHECK(saveProject(L"Cafe.ehp",&job.project)&&loadProject(L"Cafe.ehp",&p));
    CHECK(digest(&p,sizeof p)==digest(&job.project,sizeof p));
    CHECK(sittingAt(&p,2,0,NULL)==0&&sittingAt(&p,2,40,NULL)>.1f&&sittingAt(&p,2,47,NULL)==1);
    CHECK(sittingAt(&p,2,110,NULL)==1&&sittingAt(&p,3,110,NULL)==1);
    CHECK(sittingAt(&p,3,191,NULL)==0&&seatOwner(&p,-5,191)==0);
    CHECK(seatOwner(&p,-4,191)==2&&seatOwner(&p,-5,100)==3);
    CHECK(continueShot(&p,&copy)&&!copy.drama.count&&seatOwner(&copy,-4,0)==2);
    CHECK(sittingAt(&copy,2,0,NULL)==1&&sittingAt(&copy,3,0,NULL)==0);
    CHECK(contains(copy.prior[1].notes,L"我去拿钥匙"));
    observeScene(&copy,1,0,&sight);
    d.action=STAND_UP;d.target=0;
    CHECK(planBeat(&copy,&sight,&d)&&validProject(&copy)&&seatOwner(&copy,-4,47)==0);
    p.frames=170;
    CHECK(continueShot(&p,&copy)&&sittingAt(&copy,3,0,NULL)==1);
    CHECK(!contains(copy.prior[1].notes,L"我去拿钥匙"));
    p.frames=192;
    int frames[]={0,40,110,190,110};
    U32 stamp=0;
    for(int j=0;j<COUNT(frames);j++){
        int frame=frames[j];
        render(&s,&p,frame,frame>=p.cut,1280,720);
        if(j==2)stamp=digest(s.pixels,1280*720*4);
        if(j==4)CHECK(stamp==digest(s.pixels,1280*720*4));
        else{
            WCHAR name[64];wsprintfW(name,L"cafe-%d.bmp",frame);
            CHECK(bitmap(name,1280,720,s.pixels));
        }
    }
    if(exportVideo){
        U64 start=ticks();
        CHECK(openMovie(&movie,L"Cafe.avi",&p,1920,1080));
        for(int frame=0;frame<p.frames;frame++){
            render(&s,&p,frame,frame>=p.cut,1920,1080);
            if(frame==110)CHECK(bitmap(L"Cafe.bmp",1920,1080,s.pixels));
            CHECK(appendMovie(&movie,s.pixels));
        }
        CHECK(finishMovie(&movie)&&checkMovie(L"Cafe.avi",1920,1080,24,192));
        WCHAR info[96];wsprintfW(info,L"Cafe 1080p 192 frames %u ms\r\n",(U32)(ticks()-start));logLine(info);
    }
    logLine(L"Chair occupancy, sit/stand, rejection and replay PASS\r\n");
    return 0;
}
static int benchmark(void){
    setup(&p,1);
    static U32 buckets[1001];
    U32 frames=0,worst=0;
    U64 start=ticks(),now=start;
    while(now-start<60000){
        int k=(int)(frames%120);
        render(&s,&p,k,k>=p.cut,640,360);
        U64 end=ticks();
        U32 ms=(U32)(end-now);
        if(ms>worst)worst=ms;
        ++buckets[ms>=1000?1000:ms];frames++;now=end;
    }
    U32 sum=0,p95=0;
    while(p95<1000){
        sum+=buckets[p95];
        if(sum*100>=frames*95)break;
        p95++;
    }
    WCHAR msg[256];
    wsprintfW(msg,L"Headless 640x360: %u frames / %u ms, render p95 %u ms (cap 1000), worst %u ms\r\n",
        frames,(U32)(now-start),p95,worst);
    logLine(msg);return 0;
}
static int verifyFiles(void){
    setup(&p,1);
    Object *actor=&p.obj[1];
    CHECK(publishVersion(L"First.eha",actor,FALSE,L"harbor",L"init",0));
    U64 id=actor->source;
    actor->appearance=1;
    CHECK(publishVersion(L"Second.eha",actor,FALSE,L"harbor",L"edit",0));
    Asset a;CHECK(readAsset(L"Second.eha",&a));
    CHECK(a.id==id&&a.version==2&&a.parentVersion==1&&a.parent==id);
    setup(&copy,1);
    CHECK(importAsset(L"Second.eha",&copy));
    CHECK(copy.obj[3].appearance==1&&copy.obj[3].id!=actor->id);
    copy.obj[3].appearance=2;
    CHECK(!validProject(&copy));
    CHECK(publishVersion(L"Branch.eha",actor,TRUE,L"street",L"derive",0));
    CHECK(readAsset(L"Branch.eha",&a)&&a.parent==id&&a.version==1&&a.id!=id);
    CHECK(motionPreset(L"Walk.ehm",actor,TRUE));
    CHECK(!motionPreset(L"Walk.ehm",&p.obj[0],FALSE));
    CHECK(motionPreset(L"Walk.ehm",&p.obj[2],FALSE)&&p.obj[2].walk&&p.obj[2].count==2);
    p.lightAngle=45;
    CHECK(lightingPreset(L"Dusk.ehl",&p,TRUE));
    CHECK(saveCamera(L"Chase.ehc",&p.cam[1]));
    setup(&copy,0);
    CHECK(lightingPreset(L"Dusk.ehl",&copy,FALSE)&&copy.lightAngle==45&&copy.night==72);
    CHECK(loadCamera(L"Chase.ehc",&copy.cam[0])&&copy.cam[0].mode==CHASE);
    CHECK(!loadCamera(L"Walk.ehm",&copy.cam[0]));
    CHECK(delKey(actor->keys,&actor->count,119)&&actor->count==1);
    CHECK(setKey(actor->keys,&actor->count,0,actor->base,1)==0);
    Pose end=actor->base;end.position.y=4;
    CHECK(setKey(actor->keys,&actor->count,80,end,0)==1);
    CHECK(atFrame(actor,79).position.y==actor->base.position.y);
    CHECK(atFrame(actor,80).position.y==4);
    return 0;
}
static int verifyRaster(void){
    View view={ {0,0,0},{0,1,0},60,0 };
    for(int pass=0;pass<2;pass++){
        startFrame(&s,320,180,view,0,0);
        for(int k=0;k<2;k++){
            int nearFace=pass^k;
            float y=nearFace?2.f:3.f;
            triangle(&s,(Vertex){{-1,y,-1},0,0},(Vertex){{1,y,-1},1,0},
                (Vertex){{0,y,1},0,1},nearFace?0xff0000:0xff,-1);
        }
        CHECK(s.pixels[90*320+160]==0xff0000);
        triangle(&s,(Vertex){{-1,-1,0},0,0},(Vertex){{1,1,-1},1,0},(Vertex){{1,1,1},0,1},0xffffff,1);
        for(int i=0;i<320*180;i++)CHECK(s.depth[i]>=0&&s.depth[i]<13.35f);
    }
    return 0;
}
// Measure a single, unoccluded actor at a fixed lens and distance. This catches
// swollen shoulders and hems as well as seams accidentally transformed twice.
static int checkSilhouettes(void){
    setup(&p,0);
    int index=insertObject(&p,ACTOR,vec(0,0,0));
    CHECK(index==0);
    Object *actor=&p.obj[index];
    p.cam[0].eye=vec(0,3,.91f);
    p.cam[0].yaw=180;
    p.cam[0].pitch=0;
    p.cam[0].fov=37;
    for(int look=0;look<2;look++){
        actor->appearance=look;
        render(&s,&p,0,0,512,640);
        float scale=s.focal/3;
        int shoulder=0;
        for(int y=0;y<s.h;y++){
            int left=s.w,right=-1;
            for(int x=0;x<s.w;x++)if(s.ids[y*s.w+x]==actor->id){
                left=minI(left,x);right=x;
            }
            if(right<0)continue;
            CHECK(left>0&&right<s.w-1);
            float height=(.91f+(320-y)/scale)/(look?.949f:1);
            if(height>1.24f&&height<1.46f)shoulder=maxI(shoulder,right-left+1);
            if(height>1.59f)CHECK(right-left<.255f*scale);
            if(height>.19f&&height<.41f)CHECK(right-left<.39f*scale);
        }
        CHECK(shoulder>.38f*scale&&shoulder<.53f*scale);
        // Translate both actor and camera. Doubly transformed details will
        // appear a second 65 cm away, outside the full-body silhouette.
        p.cam[0].eye.x=actor->base.position.x=.65f;
        render(&s,&p,0,0,512,640);
        for(int y=0;y<s.h;y++)for(int x=0;x<s.w;x++)
            if(s.ids[y*s.w+x])CHECK(x>128&&x<384);
        p.cam[0].eye.x=actor->base.position.x=0;
    }
    logLine(L"Actor proportions and attached clothing PASS\r\n");
    return 0;
}
static BOOL customTurn(Rehearsal *job,const WCHAR *request,WCHAR *reply){
    int i=job->current;
    int slot=job->project.profiles[i].acting;
    if(i!=(job->completed%2?2:1)||lstrcmpW(job->provider.model,job->channels[slot].model)||
       lstrcmpW(job->provider.token,job->channels[slot].token)||!contains(request,job->provider.model)||
       !contains(request,L"潮汐")||contains(request,L"test-key")||
       contains(request,L"藏在书里")!=(i==2)||contains(request,L"信在抽屉")!=(i==1))return FALSE;
    if(i==1&&job->completed>=2&&(!contains(request,L"去码头")||!contains(request,L"释然")))return FALSE;
    lstrcpyW(reply,i==1?
        L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"wait\\\",\\\"target\\\":0,\\\"line\\\":\\\"走吗？\\\",\\\"memory\\\":\\\"等她回应\\\",\\\"next\\\":3,\\\"mood\\\":\\\"释然\\\",\\\"goal\\\":\\\"去码头\\\"}\"}}]}":
        L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"wait\\\",\\\"target\\\":0,\\\"line\\\":\\\"走吧。\\\",\\\"memory\\\":\\\"明天再说\\\",\\\"next\\\":2}\"}}]}");
    return TRUE;
}
static int checkCasting(void){
    static Rehearsal job;
    static Provider channels[CHANNELS]={
        {L"https://a.invalid/v1",L"alpha",L"test-key-A"},{L"https://b.invalid/v1",L"beta",L"test-key-B"}
    };
    setup(&p,1);
    lstrcpyW(p.world,L"海港小镇");
    lstrcpyW(p.profiles[1].publicFacts,L"熟悉潮汐");
    lstrcpyW(p.profiles[1].privateFacts,L"信在抽屉");
    lstrcpyW(p.profiles[2].privateFacts,L"藏在书里");
    for(int k=0;k<3;k++){
        p.profiles[1].acting=k==1?1:0;
        p.profiles[2].acting=k==0?1:0;
        job.channels=channels;job.index=1;job.open=TRUE;job.rounds=6;job.completed=0;job.project=p;
        CHECK(rehearse(&job,customTurn)&&job.completed==6);
        CHECK(continueShot(&job.project,&copy)&&!lstrcmpW(copy.drama.roles[1].goal,L"去码头"));
        CHECK(!contains(copy.prior[2].notes,L"释然"));
    }
    CHECK(saveProject(L"Open.ehp",&job.project)&&loadProject(L"Open.ehp",&copy));
    CHECK(copy.reactions[0].next==3&&contains(copy.profiles[2].privateFacts,L"藏在书里"));
    removeObject(&copy,1);
    CHECK(copy.obj[1].id==3&&contains(copy.profiles[1].privateFacts,L"藏在书里")&&!copy.profiles[2].privateFacts[0]);
    copy.profiles[1].acting=CHANNELS;CHECK(!validProject(&copy));
    logLine(L"Per-role routing, swap, shared model, private goals and continuation PASS\r\n");
    return 0;
}
// The other fixtures deliberately start without portraits to test the
// offline path. Before shipping them, give every scene the same approved
// look as the turntable. Do this only inside our isolated output folder.
static BOOL dressSamples(void){
    if(!loadProject(L"Casting.ehp",&copy)||!copy.faces[2].guides[0].enabled)return FALSE;
    const WCHAR *const names[]={L"Harbor",L"Harbor-AI",L"Cafe",L"Cafe-stage",L"Cafe-series"};
    Book *book=allocate(sizeof *book);
    BOOL ok=TRUE;
    for(int j=0;j<COUNT(names)&&ok;j++){
        WCHAR path[60];wsprintfW(path,L"%s.ehp",names[j]);
        if(!loadBook(path,book)){ok=FALSE;break;}
        for(int k=0;k<book->count;k++){
            Project *shot=&book->shots[k];
            if(shot->count<3||shot->obj[2].type!=ACTOR||
               lstrcmpW(shot->drama.roles[2].name,copy.drama.roles[2].name)){ok=FALSE;break;}
            copyLook(shot,2,&copy,2);
            if(copy.faces[1].guides[FRONT_REF].enabled){
                if(shot->obj[1].type!=ACTOR||lstrcmpW(shot->drama.roles[1].name,copy.drama.roles[1].name)){ok=FALSE;break;}
                copyLook(shot,1,&copy,1);
            }
        }
        if(!ok)break;
        if(book->count>1){ok=saveBook(path,book);continue;}
        ok=saveProject(path,book->shots)&&loadProject(path,&p)&&p.profiles[2].photo==copy.profiles[2].photo;
        if(!ok||j>=3||!argument(L"--casting"))continue;
        wsprintfW(path,L"%s.avi",names[j]);
        logLine(path);logLine(L"\r\n");
        if(!openMovie(&movie,path,&p,1920,1080)){ok=FALSE;break;}
        for(int f=0;f<p.frames;f++){
            render(&s,&p,f,f>=p.cut,1920,1080);
            if(!appendMovie(&movie,s.pixels)){pauseMovie(&movie);ok=FALSE;break;}
        }
        ok=ok&&finishMovie(&movie)&&checkMovie(path,1920,1080,p.fps,p.frames);
    }
    release(book);
    return ok;
}
// The turntable moves the camera, so it cannot demonstrate inertia.
// Hold the camera fixed instead. Stop twice and allow the ends to settle.
static int hairTake(void){
    CHECK(loadProject(L"..\\Lin-acting.ehp",&p));
    CHECK(p.count==1&&p.obj[0].type==ACTOR&&p.obj[0].appearance&&p.profiles[0].photo);
    clearBeats(&p);
    p.frames=72;p.fps=24;p.cut=p.night=p.fog=p.frames;
    Object *o=p.obj;
    o->count=p.cam[0].count=0;
    static const int frames[]={0,6,18,33,46,71};
    static const int yaw[]={0,0,54,54,0,0};
    for(int j=0;j<COUNT(frames);j++){
        Pose pose=o->base;pose.angle=(float)yaw[j];
        CHECK(setKey(o->keys,&o->count,frames[j],pose,0)>=0);
    }
    CHECK(saveProject(L"Lin-hair.ehp",&p));
    CHECK(openMovie(&movie,L"Lin-hair.avi",&p,960,540));
    U32 hash[72];
    for(int j=0;j<p.frames;j++){
        render(&s,&p,j,0,960,540);
        hash[j]=digest(s.pixels,960*540*4);
        CHECK(appendMovie(&movie,s.pixels));
    }
    CHECK(finishMovie(&movie)&&checkMovie(L"Lin-hair.avi",960,540,24,p.frames));
    clearTextureCache();
    CHECK(loadProject(L"Lin-hair.ehp",&copy));
    for(int j=68;j>=0;j-=4){
        render(&s,&copy,j,0,960,540);
        CHECK(hash[j]==digest(s.pixels,960*540*4));
    }
    logLine(L"Fixed-camera hair take, project reload and reverse seek PASS\r\n");
    return 0;
}
// A locked side view keeps the paving, chair and both feet in frame.
// Start from a carried seat, then follow the ordinary rehearsal routes.
enum { STUDY_WIDTH=384, TAKE_WIDTH=960, TAKE_HEIGHT=540, STRIP_WIDTH=TAKE_WIDTH+2*STUDY_WIDTH };
static BOOL movementStudy(const Project *project,int index,int frame,U32 *strip){
    // Copy the film before the inspector reuses the shared frame buffers.
    for(int y=0;y<TAKE_HEIGHT;y++)
        memcpy(strip+y*STRIP_WIDTH,s.pixels+y*TAKE_WIDTH,TAKE_WIDTH*sizeof(U32));
    Inspection v={BONES_MASK,-1,0,-90,4,1.24f,TRUE};
    for(int pane=0;pane<2;pane++){
        if(pane){
            // A three-quarter view opens the chest to the observer.
            // Leave the hands, feet and sockets visible under the muscles.
            v.yaw=-47;
            v.visible=ORGAN_MASK|PART_BIT(ARM_MUSCLE)|PART_BIT(LEG_MUSCLE)|
                PART_BIT(NECK_MUSCLE)|PART_BIT(FACE_MUSCLE)|(BONES_MASK^PART_BIT(RIBS));
        }
        inspectBody(&s,project,index,frame,v,STUDY_WIDTH,TAKE_HEIGHT);
        int seen=0;
        for(int y=0;y<TAKE_HEIGHT;y++){
            int src=y*STUDY_WIDTH;
            memcpy(strip+y*STRIP_WIDTH+TAKE_WIDTH+pane*STUDY_WIDTH,s.pixels+src,STUDY_WIDTH*sizeof(U32));
            for(int x=0;x<STUDY_WIDTH;x++)if(s.depth[src+x]){
                if(x==0||x==STUDY_WIDTH-1||y==0||y==TAKE_HEIGHT-1)return FALSE;
                if(s.ids[src+x]==(pane?LEG_MUSCLE:LEG_BONES)+1)seen++;
            }
        }
        if(seen<60)return FALSE;
    }
    return TRUE;
}
static int movementMicrons(Vec a,Vec b){
    Vec delta=sub(a,b);
    return (int)(1.e6f*root(dot(delta,delta))+.5f);
}
// Compare the same material sites before/after returning the tetrahedral
// displacement to the garment. The inner air gap can absorb part of it.
static void recordDrive(int *out,const BodyMotion *ref,const BodyMotion *m,const Fabric *suit){
    out[0]=movementMicrons(ref->center,m->center);
    for(int k=0;k<2;k++){
        out[1+k]=movementMicrons(ref->leg[k].knee,m->leg[k].knee);
        out[3+k]=movementMicrons(ref->leg[k].ankle,m->leg[k].ankle);
        float elbow=1000*m->elbowFlex[k];
        out[5+k]=(int)(elbow+(elbow<0?-.5f:.5f));
        out[7+k]=out[9+k]=0;
        const Fabric *panel=suit+LEG_PANEL+k;
        for(int y=(PANEL_Y+1)/2;y<PANEL_Y-1;y++)for(int x=0;x<PANEL_X;x++){
            float a=2*PI*x/PANEL_X;
            Swatch raw=panel->grid[y][x],q=clothAt(panel,cosine(a),sine(a),(float)y/(PANEL_Y-1));
            float skin=q.skin-raw.skin,shell=skin+q.gap-raw.gap;
            out[7+k]=maxI(out[7+k],(int)(1.e6f*(skin<0?-skin:skin)+.5f));
            out[9+k]=maxI(out[9+k],(int)(1.e6f*(shell<0?-shell:shell)+.5f));
        }
    }
}
static BOOL strideReadings(int index){
    static const char columns[]="frame,speed_mm_s,stance,pace,left_quad,right_quad,right_biceps,slip_um,contact_sites,lumbar_um,"
        "left_rectus_N,right_rectus_N,left_gastroc_N,right_gastroc_N,left_knee_Nm,right_knee_Nm,left_ankle_Nm,right_ankle_Nm,"
        "left_heel_mBW,right_heel_mBW,left_forefoot_mBW,right_forefoot_mBW,"
        "pelvis_um,left_knee_um,right_knee_um,left_ankle_um,right_ankle_um,left_elbow_mrad,right_elbow_mrad,"
        "left_skin_um,right_skin_um,left_cloth_um,right_cloth_um\r\n";
    HANDLE h=CreateFileW(L"Stride.csv.part",GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    BOOL ok=writeAll(h,columns,sizeof columns-1);
    static Object actor;
    static StudyPose study;
    static PoseTrace trace;
    static Fabric suit[GARMENT_PANELS];
    static Rig r;
    Vec prior={0};
    int air=0,peak=0,sites=0;
    for(int j=0;j<p.frames&&ok;j++){
        Pose mark=stagePose(&p,p.obj+index,j,&actor);
        r=(Rig){.cs=1,.shape=&p.profiles[index].shape};
        actorCues(&r,&p,index,&actor,mark,j);
        capturePose(&r,&actor,mark,j,p.fps,&study);
        // Single unladen actor. Reconstruct in the unscaled local frame
        // before the inspector maps hip, knee and ankle to world space.
        BodyMotion m=bodyMotion(&actor,mark,r.action,r.route,j,p.fps,study.width,study.height,r.seated,r.cushion);
        static BodyMotion reference;
        reference=m;
        static FibreField field;
        poseFibres(&field,&trace,&r,&actor,mark,&m,j,p.fps,study.width,study.height);
        poseOutfit(suit,&trace,&field,study.width,study.height,m.fold);
        int change[11];
        recordDrive(change,&reference,&m,suit);
        if((!m.leg[0].flight&&change[3])||(!m.leg[1].flight&&change[4])||
           movementMicrons(m.center,study.motion.center)>1){
            logLine(L"Stride: planted ankle moved or inspector disagrees with driven pelvis\r\n");
            CloseHandle(h);return FALSE;
        }
        if(m.run>.98f)for(int side=0;side<2;side++){
            const ArmJoints *a=study.arm+side;
            if(dot(unit(sub(a->wrist,a->elbow)),unit(sub(a->palm,a->wrist)))<.97f){
                logLine(L"Stride: running wrist deflected from forearm\r\n");
                CloseHandle(h);return FALSE;
            }
            const Vec *d=a->finger[1];
            if(dot(unit(sub(d[1],d[0])),unit(sub(d[3],d[2])))>.65f){
                logLine(L"Stride: straight running fingers\r\n");CloseHandle(h);return FALSE;
            }
        }
        if(r.greeting>.98f){
            const Vec *d=study.arm[1].finger[1];
            if(dot(unit(sub(d[1],d[0])),unit(sub(d[3],d[2])))<.96f){
                logLine(L"Stride: clenched waving fingers\r\n");CloseHandle(h);return FALSE;
            }
        }
        int contact=0;
        for(int k=0;k<GARMENT_PANELS;k++)for(int y=0;y<PANEL_Y;y++)for(int x=0;x<PANEL_X;x++)
            if(suit[k].grid[y][x].pressure>.000001f)contact++;
        int stance=(m.leg[0].flight?0:1)+(m.leg[1].flight?0:2);
        Vec shift=sub(mark.position,prior);prior=mark.position;
        int speed=j?(int)(1000*root(dot(shift,shift))*p.fps+.5f):0;
        float slip=0;
        for(int side=0;side<2;side++)for(int k=0;k<FIBRE_REGIONS;k++){
            const FibreBand *band=&field.side[side][k];
            Vec d=sub(band->skin.pull,band->fascia.pull);
            if(dot(d,d)>slip)slip=dot(d,d);
        }
        Vec waist=sub(study.spine.joint[4].center,vec(0,0,vertebraHeight(4)));
        if(!stance)air++;
        sites=maxI(sites,contact);peak=maxI(peak,speed);
        static WCHAR line[416];static char row[416];
        int n=wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",j,speed,stance,(int)(1000*m.run+.5f),
            (int)(1000*m.limb[0][SOFT_THIGH].front+.5f),(int)(1000*m.limb[1][SOFT_THIGH].front+.5f),
            (int)(1000*m.limb[1][SOFT_UPPER].front+.5f),(int)(1.e6f*root(slip)+.5f),contact,(int)(1.e6f*root(dot(waist,waist))+.5f));
        // Use the paths from this pose, including the force history.
        // Signed moments: knee flexion and dorsiflexion are positive.
        for(int track=0;track<6;track++)for(int k=0;k<2;k++){
            const MuscleBank *bank=field.bank+k;
            const LegPose *leg=m.leg+k;
            float value;
            if(track<2)value=bank->path[track?GASTROCNEMIUS:RECTUS_FEMORIS].force;
            else if(track<4)value=bank->moment[track==2?KNEE_FLEX:ANKLE_FLEX];
            else{
                // Only the gait cycle has a rolling support distribution.
                // Report thousandths of body weight, not pad indentation.
                float heel=leg->cushion[0],fore=leg->cushion[1]+leg->cushion[2]+leg->cushion[3];
                value=heel+fore>0?1000*leg->reaction*(track==4?heel:fore)/(heel+fore):0;
            }
            n+=wsprintfW(line+n,L",%d",(int)(value+(value<0?-.5f:.5f)));
        }
        for(int i=0;i<COUNT(change);i++)n+=wsprintfW(line+n,L",%d",change[i]);
        line[n++]='\r';line[n++]='\n';
        for(int i=0;i<n;i++)row[i]=(char)line[i];
        ok=writeAll(h,row,(U32)n);
    }
    WCHAR msg[160];
    wsprintfW(msg,L"Stride: %d frames, peak %d mm/s, %d airborne, up to %d garment contacts\r\n",p.frames,peak,air,sites);
    logLine(msg);
    if(ok&&air&&peak>2700&&sites)return finishFile(h,L"Stride.csv.part",L"Stride.csv",FALSE);
    CloseHandle(h);
    return FALSE;
}
static int rounded(float value){return (int)(value+(value<0?-.5f:.5f));}
static int milli(float value){return rounded(1000*value);}
typedef struct { Vec com; float bank; } BalanceReading;
// Sample both takes through the greeting. After touchdown, differences
// in effort can still change breathing and weight transfer. Cache one
// pass of the control so the two histories never alternate per frame.
static BalanceReading sampleBalance(const Project *take,int i,int j,Rig *r,StudyPose *pose,Vec *at){
    static Object actor;
    Pose mark=stagePose(take,take->obj+i,j,&actor);
    *r=(Rig){.cs=1,.shape=&take->profiles[i].shape};
    authoredCues(r,take,i,&actor,mark,j);
    capturePose(r,&actor,mark,j,take->fps,pose);
    *at=sub(mark.position,take->drama.beats->from.position);
    if(j<=take->drama.beats->last){
        const BalanceFrame *b=&walkAt(&take->routes->walk,j)->body;
        return (BalanceReading){b->com,b->trunk.y};
    }
    Vec com=add(*at,vec(lifeTrack(take,i)[j].shift,0,pose->motion.center.z*pose->height));
    return (BalanceReading){com,pose->motion.roll};
}
static int autonomyRow(WCHAR *line,int j,const WalkPlan *route,BalanceReading twin){
    static StudyPose pose;
    static Rig r;
    int i=findObject(&p,p.drama.beats->actor);
    Vec at;
    BalanceReading reading=sampleBalance(&p,i,j,&r,&pose,&at);
    const LifeSample *life=lifeTrack(&p,i)+j;
    Anatomy organs=anatomyAt(&r.expression,j,p.fps,p.obj[i].appearance);
    const WalkFrame *f=walkAt(route,j);
    const BalanceFrame *a=&f->body;
    int phase=j<=p.drama.beats->last?0:j<p.drama.beats[1].first?1:2;
    Vec com=reading.com,v=a->velocity,left=a->foot[0],right=a->foot[1],cop=a->pressure;
    float load[2]={a->load[0],a->load[1]};
    if(phase){
        const BodyMotion *m=&pose.motion;
        v=vec(life->rate,0,0);cop=add(at,m->pressure);
        left=add(at,m->leg[0].sole);right=add(at,m->leg[1].sole);
        for(int k=0;k<2;k++)load[k]=9.81f*a->mass*m->leg[k].reaction;
    }
    Physique traits=route->physique;
    int n=wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
        j,milli(com.x),milli(com.y),milli(com.z),milli(root(v.x*v.x+v.y*v.y)),
        milli(left.x),milli(left.y),milli(left.z),milli(right.x),milli(right.y),milli(right.z),
        (int)(load[0]+.5f),(int)(load[1]+.5f),milli(f->friction),a->steps,
        (int)pose.field.bank[0].path[VASTI].force,(int)pose.field.bank[1].path[VASTI].force,
        milli(cop.x),milli(cop.y),(int)f->yaw[0],(int)f->yaw[1]);
    return n+wsprintfW(line+n,L",%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
        phase,rounded(a->push.x),rounded(a->push.y),milli(twin.com.x),milli(twin.com.y),
        milli(f->placement.x),milli(f->placement.y),milli(f->startle),milli(life->work),milli(organs.breath),
        milli(organs.swallow),milli(life->shift),milli(life->finger[0]),traits.kg,traits.strength,traits.cadence,traits.endurance,
        milli(phase?pose.motion.leg[0].reaction:f->bearing[0]),milli(phase?pose.motion.leg[1].reaction:f->bearing[1]),
        milli(reading.bank),milli(twin.bank),milli(r.greeting));
}
static BOOL autonomyScene(int index,Vec start,WalkPlan *freePlan){
    lstrcpyW(p.drama.direction,L"沿着海边往前走。受到两次侧推后站稳，稍歇片刻，向等候的人招手。");
    p.profiles[index].physique=(Physique){72,104,98,91};
    if(!planWalk(&p,index,0,add(start,vec(0,4.2f,0)),0))return FALSE;
    *freePlan=p.routes->walk;
    static Observation scene;
    observeScene(&p,index,p.frames+4*p.fps,&scene);
    Decision wave={.action=GREET};
    if(!planBeat(&p,&scene,&wave))return FALSE;
    p.frames+=p.fps/2;p.cut=p.night=p.fog=p.frames;
    if(!disturbWalk(&p,index,15,DROP_LEFT,3)||!disturbWalk(&p,index,65,DROP_RIGHT,2))return FALSE;
    Camera *c=p.cam;
    c->fov=41;c->yaw=147;c->pitch=-9.8f;
    for(int j=0;j<p.frames;j+=14){
        Vec aim=walkAt(freePlan,j)->root.position;
        Vec eye=add(start,vec(1.63f,2.52f+aim.y,1.45f));
        if(setKey(c->keys,&c->count,j,(Pose){eye,c->yaw,c->pitch},0)<0)return FALSE;
    }
    c->eye=c->keys[0].pose.position;
    return TRUE;
}
static BOOL walkReadings(const WalkPlan *route,const WalkPlan *freePlan,BOOL continuous,BOOL autonomy){
    static const char physical[]=",phase,push_x_N,push_y_N,unforced_x_mm,unforced_y_mm,retarget_x_mm,retarget_y_mm,guard_milli,work_milli,breath_milli,swallow_milli,sway_mm,curl_mrad,mass_kg,strength_pct,cadence_pct,endurance_pct,sensed_left_milli,sensed_right_milli,bank_mrad,unforced_bank_mrad,greeting_milli\r\n";
    static const char control[]=",left_support,left_propel,left_clear,left_brake,left_stabilize,right_support,right_propel,right_clear,right_brake,right_stabilize,left_loss,right_loss,capture_error_mm,correction_mm_s2,trunk_hip_mrad,blade_delta_mm,locomotion,stop_speed_mm_s\r\n";
    static const char columns[]="frame,com_x_mm,com_y_mm,com_z_mm,speed_mm_s,left_x_mm,left_y_mm,left_z_mm,"
        "right_x_mm,right_y_mm,right_z_mm,left_N,right_N,friction_milli,footfalls,left_quad_N,right_quad_N,"
        "pressure_x_mm,pressure_y_mm,left_deg,right_deg\r\n";
    static const char crossing[]=",extra_x_mm,extra_y_mm,free_x_mm,free_y_mm,phase,left_heel_N,left_inner_N,left_outer_N,left_toe_N,right_heel_N,right_inner_N,right_outer_N,right_toe_N,trunk_hip_mrad,blade_delta_mm,left_pitch_mrad,right_pitch_mrad\r\n";
    static BalanceReading reference[MAX_FRAMES];
    if(autonomy){
        static StudyPose pose;
        static Rig rig;
        Vec at;
        copy=p;copy.routes->walk=*freePlan;
        int i=findObject(&copy,copy.drama.beats->actor);
        if(i<0||!validProject(&copy))return FALSE;
        for(int j=0;j<copy.frames;j++)
            reference[j]=sampleBalance(&copy,i,j,&rig,&pose,&at);
    }
    HANDLE file=CreateFileW(L"Walk.csv.part",GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return FALSE;
    BOOL ok=writeAll(file,columns,freePlan?sizeof columns-3:sizeof columns-1);
    if(ok&&autonomy)ok=writeAll(file,physical,sizeof physical-1);
    else if(ok&&continuous)ok=writeAll(file,control,sizeof control-1);
    else if(ok&&freePlan)ok=writeAll(file,crossing,sizeof crossing-1);
    for(int j=0;j<p.frames&&ok;j++){
        const WalkFrame *f=walkAt(route,j);
        const BalanceFrame *a=&f->body;
        Vec v=a->velocity;
        WCHAR line[320];char row[320];
        int n=wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
            j,milli(a->com.x),milli(a->com.y),milli(a->com.z),milli(root(v.x*v.x+v.y*v.y)),
            milli(a->foot[0].x),milli(a->foot[0].y),milli(a->foot[0].z),
            milli(a->foot[1].x),milli(a->foot[1].y),milli(a->foot[1].z),
            (int)(a->load[0]+.5f),(int)(a->load[1]+.5f),milli(f->friction),a->steps,
            (int)a->field.bank[0].path[VASTI].force,(int)a->field.bank[1].path[VASTI].force,
            milli(a->pressure.x),milli(a->pressure.y),(int)f->yaw[0],(int)f->yaw[1]);
        if(autonomy)n=autonomyRow(line,j,route,reference[j]);
        else if(continuous){
            const Synergy *l=f->pool,*r=l+1;
            Vec stop=walkAt(freePlan,j)->body.velocity;
            n-=2;
            n+=wsprintfW(line+n,L",%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
                milli(l->support),milli(l->propel),milli(l->clear),milli(l->brake),milli(l->stabilize),
                milli(r->support),milli(r->propel),milli(r->clear),milli(r->brake),milli(r->stabilize),
                milli(f->fatigue[0]),milli(f->fatigue[1]),milli(f->captureError),
                milli(root(dot(f->correction,f->correction))),milli(a->trunk.z-a->hip.z),
                milli(a->blade[0].x-a->blade[1].x),milli(f->travel),milli(root(stop.x*stop.x+stop.y*stop.y)));
        }else if(freePlan){
            int tick=j*BALANCE_HZ/p.fps;
            int stop=firstPause(route);
            int start=walkStepStart(route,stop);
            int end=start+route->pause[stop]*(BALANCE_HZ/4);
            int phase=tick<start?0:tick<end?1:2;
            Vec v0=walkAt(freePlan,j)->body.com;
            Vec peer=sub(stagePose(&p,p.obj+1,j,NULL).position,p.drama.beats->from.position);
            const float *l=f->pad[0],*r=f->pad[1];
            n-=2;
            n+=wsprintfW(line+n,L",%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
                milli(peer.x),milli(peer.y),milli(v0.x),milli(v0.y),phase,
                (int)(l[0]+.5f),(int)(l[1]+.5f),(int)(l[2]+.5f),(int)(l[3]+.5f),
                (int)(r[0]+.5f),(int)(r[2]+.5f),(int)(r[1]+.5f),(int)(r[3]+.5f),
                milli(a->trunk.z-a->hip.z),milli(a->blade[0].x-a->blade[1].x),milli(a->pitch[0]),milli(a->pitch[1]));
        }
        for(int k=0;k<n;k++)row[k]=(char)line[k];
        ok=writeAll(file,row,(U32)n);
    }
    if(ok)return finishFile(file,L"Walk.csv.part",L"Walk.csv",FALSE);
    CloseHandle(file);return FALSE;
}
static BOOL crossingScene(Vec start,int index,WalkPlan *freePlan){
    lstrcpyW(p.drama.direction,L"走到正前方三米八处。有人横穿步道时，保持距离，等对方通过再继续。");
    if(!planWalk(&p,index,0,add(start,vec(0,3.8f,0)),0))return FALSE;
    *freePlan=p.routes->walk;
    int extra=1;
    if(GetFileAttributesW(L"..\\Lin-acting.ehp")!=INVALID_FILE_ATTRIBUTES){
        if(!loadProject(L"..\\Lin-acting.ehp",&copy)||copy.count!=1||copy.obj->type!=ACTOR)return FALSE;
        copyLook(&p,extra,&copy,0);p.drama.roles[extra]=copy.drama.roles[0];
    }
    Object *o=p.obj+extra;
    o->base.angle=-90;o->walk=1;
    Pose to={add(start,vec(2.1f,2.6f,0)),-90};
    int last=p.drama.beats->last;
    if(setKey(o->keys,&o->count,0,o->base,0)<0||
        setKey(o->keys,&o->count,last,to,0)<0)return FALSE;
    if(validProject(&p)||!adaptWalk(&p,p.fps/2)||firstPause(&p.routes->walk)<0)return FALSE;
    // Let the pedestrian leave the shot at the same speed, short of the rail.
    to.position.x+=.70f;
    if(setKey(o->keys,&o->count,last+last/6,to,0)<0)return FALSE;
    Camera *c=p.cam;
    c->eye=add(start,vec(4.08f,.50f,1.77f));
    c->fov=39;c->pitch=-14.2f;c->yaw=70;
    WCHAR msg[120];
    wsprintfW(msg,L"Replan at frame %d, yield %d ms, %d frames of actor interaction\r\n",
        p.fps/2,p.routes->walk.pause[firstPause(&p.routes->walk)]*250,p.frames);logLine(msg);
    return TRUE;
}
static BOOL saveStill(const WCHAR *name,int width,int height){
    U8 *image=allocate(width*height*4);
    int n=jpegEncode(s.pixels,width,height,image,width*height*4);
    HANDLE file=CreateFileW(name,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    BOOL ok=file!=INVALID_HANDLE_VALUE&&n>0&&writeAll(file,image,(U32)n);
    if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
    release(image);return ok;
}
static BOOL takeStill(int frame,int width,int height){
    WCHAR name[52];
    wsprintfW(name,L"Pose-%03d.jpg",frame);
    return saveStill(name,width,height);
}
// Measure an unposed frame once. Frame the head using the eye line and
// eye-to-chin distance of the frontal crop. Solve only the camera, leaving
// the fitted breadth, facial proportions and all five poses untouched.
static Camera portraitLens(int side){
    Camera *c=p.cam;
    pictureCamera(c,p.profiles->shape.height,0,FALSE);
    EyePreview neutral={0,0,1,FALSE,TRUE,TRUE};
    renderPortrait(&s,&p,0,side,&neutral);
    const Mark *m=p.faces->guides[FRONT_REF].point;
    Vec a=sub(s.profileRoot,s.eye),b=sub(s.profileBase,s.eye);
    float d=dot(a,s.forward),h=dot(sub(a,b),s.up);
    if(d<.5f||h<.045f)return *c;
    float x=.5f*(m[0].x+m[1].x+1)/PHOTO_SIDE-.5f;
    float y=.5f*(m[0].y+m[1].y+1)/PHOTO_SIDE-.5f;
    float span=(m[11].y+.5f)/PHOTO_SIDE-.5f-y;
    float lo=16,hi=30;
    for(int i=0;i<13;i++){
        float mid=.5f*(lo+hi),u=.5f*mid*DEG;
        if(.5f*h*cosine(u)>span*d*sine(u))lo=mid;else hi=mid;
    }
    c->fov=.5f*(lo+hi);
    float rad=c->fov*.5f*DEG,width=2*d*sine(rad)/cosine(rad);
    float dx=clamp(dot(a,s.right)-x*width,-.047f,.047f);
    float dy=clamp(dot(a,s.up)+y*width,-.075f,.075f);
    c->eye=add(c->eye,add(mul(s.right,dx),mul(s.up,dy)));
    return *c;
}
// Compare visible surfaces in the moving head frame. Measure the bridge
// below the eyes, clear of the lids and the mobile nasal wings. Use the
// pose solver for orientation only; all offsets come from raster depth.
enum { BRIDGE_SAMPLES=9 };
static BOOL bridgeSamples(int frame,float *out,int *mouth){
    static Rig rig;
    static StudyPose raw;
    static Makeup portrait;
    static Object body;
    Pose pose=stagePose(&p,p.obj,frame,&body);
    // A fitted head includes voluntary pitch and roll even at rest.
    if(!frame&&!bindMakeup(&portrait,&p,0,360))return FALSE;
    rig=(Rig){.cs=1,.shape=&p.profiles->shape,.features=&p.faces->features,.makeup=&portrait};
    authoredCues(&rig,&p,0,&body,pose,frame);
    capturePose(&rig,&body,pose,frame,p.fps,&raw);
    Rig *h=&raw.head;
    Vec origin=world(h,vec(0,0,0));
    Vec right=turn(sub(world(h,vec(1,0,0)),origin),pose.angle);
    Vec front=turn(sub(world(h,vec(0,1,0)),origin),pose.angle);
    Vec up=turn(sub(world(h,vec(0,0,1)),origin),pose.angle);
    if(dot(unit(up),unit(sub(s.profileRoot,s.profileBase)))<.99999f)return FALSE;
    float det=dot(right,cross(front,up));
    if(!(det>.01f))return FALSE;
    Vec ix=mul(cross(front,up),1000/det),iy=mul(cross(up,right),1000/det);
    Vec iz=mul(cross(right,front),1000/det);
    Vec eye=sub(s.eye,s.profileRoot);
    float weight[BRIDGE_SAMPLES]={0};
    memset(out,0,sizeof(float)*BRIDGE_SAMPLES);*mouth=0;
    for(int y=0;y<s.h;y++)for(int x=0;x<s.w;x++){
        int i=y*s.w+x;
        if(s.ids[i]!=body.id||s.depth[i]<=0)continue;
        if(oralSample(s.bounce[i])){(*mouth)++;continue;}
        if(s.bounce[i]>PHOTO_SKIN)continue;
        Vec ray=add(s.forward,add(mul(s.right,(x+.5f-s.w*.5f)/s.focal),
            mul(s.up,(s.h*.5f-y-.5f)/s.focal)));
        Vec point=add(eye,mul(ray,1/s.depth[i]));
        float a=dot(point,ix),b=-dot(point,iz);
        if(a< -7||a>7||b<7||b>25)continue;
        for(int j=0;j<BRIDGE_SAMPLES;j++){
            float dx=a-4*(j%3-1),dz=b-10-6*(j/3);
            float w=clamp(1-(dx*dx+dz*dz)/4,0,1);
            weight[j]+=w;
            out[j]+=w*dot(point,iy);
        }
    }
    for(int j=0;j<BRIDGE_SAMPLES;j++){
        if(!(weight[j]>1))return FALSE;
        out[j]/=weight[j];
        if(!(out[j]>-60&&out[j]<60))return FALSE;
    }
    return TRUE;
}
// Render the actual timeline with one fixed lens. Do not override opening
// or gaze. The two actors have different blink clocks and speech loads.
static int portraitMotion(int actor,U32 look){
    enum { SIDE=608, FRAMES=72 };
    p.frames=FRAMES;p.fps=24;p.cut=p.night=p.fog=FRAMES;
    Object *o=p.obj;
    Beat *beat=p.drama.beats;
    // A playing beat overrides object keyframes. Express both turns
    // on the performance track and verify the rendered pose below.
    Pose side=o->base;side.angle=34;
    p.drama.count=3;
    beat[0]=(Beat){o->id,0,STAY,3,17,o->base,o->base,L"你看，"};
    beat[1]=(Beat){o->id,0,FACE_ACTOR,18,40,o->base,side,L"天亮了。"};
    beat[2]=(Beat){o->id,0,FACE_ACTOR,41,71,side,o->base,L""};
    Camera lens=portraitLens(SIDE);
    p.cam[0]=lens;
    // Keep the film and its neutral study paired without embedding a
    // source image. Include both camera and performance in the cue ID.
    CHECK(stagePose(&p,o,30,NULL).angle>33&&stagePose(&p,o,71,NULL).angle==0);
    U32 cue=digest(beat,3*sizeof *beat)^
        digest(&lens.eye,sizeof lens.eye)^digest(&lens.fov,sizeof lens.fov);
    EyePreview clean={0,0,-1,FALSE,FALSE,TRUE};
    U32 hashes[FRAMES],depths[FRAMES],skull=0;
    float neutral[BRIDGE_SAMPLES]={0},peak=0;
    float worst=0;
    int cells=0,flips=0;
    int quiet=0,spoken=0;
    WCHAR path[96];
    int closed=-1,changes=0;
    Vec straight={0},turned={0};
    for(int j=0;j<FRAMES;j++){
        s.skullId=0;
        renderPortrait(&s,&p,j,SIDE,&clean);
        if(!j)straight=s.profileRoot;
        if(j==32)turned=s.profileRoot;
        if(!j){
            skull=s.skullId;
            wsprintfW(path,L"Motion-%d-%08X%08X-%08X.avi",actor,look,skull,cue);
            CHECK(openMovie(&movie,path,&p,SIDE,SIDE));
        }
        hashes[j]=digest(s.pixels,SIDE*SIDE*4);
        depths[j]=digest(s.depth,SIDE*SIDE*4);
        int count,inverted;
        float error=lastFaceVolumeError(&count,&inverted);
        if(!j)cells=count;
        if(count!=cells||!(error>=0)){
            pauseMovie(&movie);logLine(L"FAILED facial lattice drift\r\n");return 1;
        }
        if(error>worst)worst=error;
        flips+=inverted;
        float samples[BRIDGE_SAMPLES];
        int mouth;
        if(!bridgeSamples(j,samples,&mouth)){
            pauseMovie(&movie);logLine(L"FAILED missing visible nasal bridge samples\r\n");return 1;
        }
        if(!j)memcpy(neutral,samples,sizeof neutral);
        if(j>=3&&j<=40)spoken=maxI(spoken,mouth);
        if(!j||j>65)quiet=maxI(quiet,mouth);
        for(int k=0;k<BRIDGE_SAMPLES;k++){
            float d=samples[k]-neutral[k];
            if(d*d>peak)peak=d*d;
        }
        if(j&&hashes[j]!=hashes[j-1])changes++;
        if(blinkAperture((float)j/p.fps,(U32)p.profiles->photo,o->appearance)<.08f)closed=j;
        if(!skull||s.skullId!=skull||s.ids[(SIDE/2)*(SIDE+1)]!=o->id||!appendMovie(&movie,s.pixels)){
            pauseMovie(&movie);logLine(L"FAILED portrait motion identity, framing or encoder\r\n");return 1;
        }
    }
    CHECK(finishMovie(&movie)&&checkMovie(path,SIDE,SIDE,p.fps,p.frames));
    WCHAR report[128];
    wsprintfW(report,L"Portrait motion: actor %d, bridge peak %d um, quiet / speech oral pixels %d / %d\r\n",
        actor,(int)(root(peak)*1000+.5f),quiet,spoken);
    logLine(report);
    CHECK(peak<4&&spoken>quiet+10);
    wsprintfW(report,L"Cheek: actor %d, %d elements, peak mean error %d ppm, %d inversions\r\n",
        actor,cells,(int)(worst*1000000+.5f),flips);
    logLine(report);
    CHECK(cells>0&&worst<.04f&&flips==0);
    CHECK(changes>=65&&closed>2&&closed<FRAMES-5);
    CHECK(dot(sub(straight,turned),sub(straight,turned))>.0004f);
    CHECK(dot(sub(s.profileRoot,straight),sub(s.profileRoot,straight))<.000225f);
    clearTextureCache();
    int probes[]={71,closed+4,closed+1,closed,closed-1,16,0};
    for(int j=0;j<COUNT(probes);j++){
        renderPortrait(&s,&p,probes[j],SIDE,&clean);
        CHECK(s.skullId==skull&&digest(s.pixels,SIDE*SIDE*4)==hashes[probes[j]]);
        CHECK(digest(s.depth,SIDE*SIDE*4)==depths[probes[j]]);
    }
    wsprintfW(report,L"Portrait motion: actor %d, blink %d, %d changes, reverse seek PASS\r\n",
        actor,closed,changes);
    logLine(report);
    return 0;
}
// Same fitted actor, five viewing angles. The skull check reads the
// neutral scaffold actually used by both the film and the inspector.
static int portraitStudy(BOOL includeReferences,BOOL motion){
    enum { SIDE=608 };
    const WCHAR *projects[]={L"..\\Zhou-acting.ehp",L"..\\Lin-acting.ehp"};
    static const int angles[]={-68,-36,0,36,68};
    static char csv[4096]="actor,pose,yaw,look,skull\r\n";
    int end=sizeof "actor,pose,yaw,look,skull\r\n"-1,actors=0;
    for(int actor=0;actor<COUNT(projects);actor++){
        if(GetFileAttributesW(projects[actor])==INVALID_FILE_ATTRIBUTES)continue;
        CHECK(loadProject(projects[actor],&copy)&&copy.count==1&&copy.obj->type==ACTOR);
        setup(&p,0);
        CHECK(insertObject(&p,ACTOR,vec(0,0,0))==0);
        copyLook(&p,0,&copy,0);
        CHECK(p.profiles->photo&&p.faces->guides[FRONT_REF].enabled);
        U32 look=digest(p.profiles,sizeof *p.profiles)^digest(p.faces,sizeof *p.faces),skull=0;
        p.night=MAX_FRAMES;p.drama.count=1;
        if(motion){
            CHECK(!portraitMotion(actor,look));
            actors++;continue;
        }
        Beat *beat=p.drama.beats;
        *beat=(Beat){p.obj->id,0,STAY,4,28,p.obj->base,p.obj->base,L"啊"};
        int speak=0;
        float opening=0;
        for(int t=beat->first;t<=beat->last;t++){
            Expression e=expressionAt(&p,0,t,p.obj->base,beat);
            if(e.jaw>opening){opening=e.jaw;speak=t;}
        }
        CHECK(opening>.32f);
        Camera lens=portraitLens(SIDE),front={0};
        pictureCamera(&front,p.profiles->shape.height,0,FALSE);
        for(int i=0;i<COUNT(angles);i++){
            int yaw=angles[i];
            p.obj->base.angle=(float)yaw;
            beat->from=beat->to=p.obj->base;
            Camera *c=p.cam;
            pictureCamera(c,p.profiles->shape.height,yaw,FALSE);
            c->fov=lens.fov;c->eye.z=lens.eye.z;
            c->eye.x+=lens.eye.x-front.eye.x;
            U32 rest=0;
            for(int pose=0;pose<5;pose++){
                int frame=pose==1||pose==4?speak:0;
                s.skullId=0;
                if(pose<3){
                    EyePreview eyes={0,0,pose==2?0.f:1.f,FALSE,TRUE,TRUE};
                    renderPortrait(&s,&p,frame,SIDE,&eyes);
                    U32 geometry=digest(s.depth,SIDE*SIDE*4);
                    if(!pose)rest=geometry;else CHECK(geometry!=rest);
                    CHECK(s.ids[(SIDE/2)*(SIDE+1)]==p.obj->id);
                }else{
                    U32 mask=PART_BIT(SKULL)|PART_BIT(DENTAL)|PART_BIT(GLOBES);
                    if(pose==4)mask|=PART_BIT(FACE_MUSCLE);
                    Inspection view={mask,-1,0,(float)-yaw,0,.94f};
                    inspectBody(&s,&p,0,frame,view,SIDE,SIDE);
                    int visible=0;
                    for(int a=0;a<SIDE*SIDE;a++)if(s.ids[a]==1+(pose==3?SKULL:FACE_MUSCLE))visible++;
                    CHECK(visible>350);
                }
                if(!i&&!pose)skull=s.skullId;
                CHECK(skull&&skull==s.skullId);
                WCHAR path[64],line[96];
                wsprintfW(path,L"Portrait-%d-%d-%d.jpg",actor,pose,yaw);
                CHECK(saveStill(path,SIDE,SIDE));
                int n=wsprintfW(line,L"%d,%d,%d,%08X,%08X\r\n",actor,pose,yaw,look,skull);
                CHECK(n>0&&end+n<(int)sizeof csv);
                for(int k=0;k<n;k++)csv[end++]=(char)line[k];
            }
        }
        // Only emit source likenesses on explicit request. Use the same
        // square crop as fitting, never copy PNG metadata or invent a view.
        if(includeReferences)for(int view=0;view<VIEW_TOTAL;view++){
            U64 id=referenceId(&p,0,view);
            if(!id)continue;
            int bytes;
            const U8 *png=getOriginal(id,&bytes);
            CHECK(s.pixels);
            if(bytes){
                CHECK(png&&decodeTexture(png,bytes,s.pixels,SIDE));
            }else{
                const U32 *preview=getPhoto(id);
                CHECK(preview);
                for(int y=0;y<SIDE;y++)for(int x=0;x<SIDE;x++)
                    s.pixels[y*SIDE+x]=preview[(y*PHOTO_SIDE/SIDE)*PHOTO_SIDE+x*PHOTO_SIDE/SIDE];
            }
            WCHAR name[64];
            wsprintfW(name,L"Reference-%d-%08X-%d.jpg",actor,look,view);
            CHECK(saveStill(name,SIDE,SIDE));
        }
        WCHAR report[128];
        wsprintfW(report,L"Cranium: actor %d, neutral %08X, speech frame %d, jaw %d permille, 25 views PASS\r\n",
            actor,skull,speak,(int)(opening*1000));
        logLine(report);actors++;
    }
    CHECK(actors);
    if(motion)return 0;
    HANDLE f=CreateFileW(L"Portrait.csv.part",GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
    CHECK(f!=INVALID_HANDLE_VALUE);
    if(!writeAll(f,csv,end)){CloseHandle(f);return 1;}
    CHECK(finishFile(f,L"Portrait.csv.part",L"Portrait.csv",FALSE));
    return 0;
}
// Repeat the exact same facial pose under a moving key before testing
// lids/gaze separately. Keep the exposure test independent of the street.
static int lampStudy(void){
    enum { SIDE=608 };
    const WCHAR *projects[]={L"..\\Zhou-acting.ehp",L"..\\Lin-acting.ehp"};
    static const int gaze[]={-32,-16,0,16,32,16,0,0,0};
    static const int lid[]={100,100,100,100,100,74,43,0,60};
    static const char columns[]="actor,view,step,angle,night,gaze,lid,depth,look\r\n";
    static char csv[4096];
    int end=sizeof columns-1,actors=0;
    memcpy(csv,columns,end);
    for(int actor=0;actor<COUNT(projects);actor++){
        if(GetFileAttributesW(projects[actor])==INVALID_FILE_ATTRIBUTES)continue;
        CHECK(loadProject(projects[actor],&copy)&&copy.count==1&&copy.obj->type==ACTOR);
        setup(&p,0);
        CHECK(insertObject(&p,ACTOR,vec(0,0,0))==0);
        copyLook(&p,0,&copy,0);
        CHECK(p.profiles->photo&&p.faces->guides[FRONT_REF].enabled);
        U32 look=digest(p.profiles,sizeof *p.profiles)^digest(p.faces,sizeof *p.faces);
        for(int view=0;view<3;view++){
            int yaw=view==1?52:0;
            p.obj->base.angle=(float)yaw;
            Camera *c=p.cam;
            pictureCamera(c,p.profiles->shape.height,yaw,FALSE);
            c->fov=16.5f;
            c->eye.z+=.021f;
            if(view==2){c->fov=8.25f;c->eye.z+=.024f;c->eye.x=0;}
            U32 geometry=0,first=0,previous=0,partial=0;
            EyePreview eyes={0,0,1,FALSE,TRUE};
            for(int step=0;step<(view==2?COUNT(lid):16);step++){
                int night=step>=12,angle=view==2?0:night?(step-12)*90:step*30;
                int aim=view==2?gaze[step]:0,open=view==2?lid[step]:100;
                eyes.x=aim*.1f;eyes.opening=open*.01f;
                p.night=night?0:MAX_FRAMES;
                p.lightAngle=(float)angle;
                renderPortrait(&s,&p,0,SIDE,&eyes);
                CHECK(s.ids[(SIDE/2)*(SIDE+1)]==p.obj->id);
                U32 z=digest(s.depth,SIDE*SIDE*4),image=digest(s.pixels,SIDE*SIDE*4);
                if(!step){geometry=z;first=image;}
                if(view!=2)CHECK(z==geometry&&(!step||image!=previous));
                if(view==2&&step==6)partial=z;
                if(view==2&&step==7)CHECK(z!=partial&&z!=geometry);
                previous=image;
                WCHAR path[64],line[96];
                wsprintfW(path,L"Lamp-%d-%d-%02d.jpg",actor,view,step);
                CHECK(saveStill(path,SIDE,SIDE));
                int n=wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d,%08X,%08X\r\n",
                    actor,view,step,angle,night,aim,open,z,look);
                CHECK(n>0&&end+n<(int)sizeof csv);
                for(int k=0;k<n;k++)csv[end++]=(char)line[k];
            }
            p.night=MAX_FRAMES;p.lightAngle=0;
            eyes.x=view==2?gaze[0]*.1f:0;eyes.opening=1;
            renderPortrait(&s,&p,0,SIDE,&eyes);
            CHECK(digest(s.depth,SIDE*SIDE*4)==geometry&&digest(s.pixels,SIDE*SIDE*4)==first);
        }
        actors++;
    }
    if(!actors){logLine(L"Provide Zhou-acting.ehp or Lin-acting.ehp in the working directory.\r\n");return 1;}
    HANDLE f=CreateFileW(L"Lamp.csv.part",GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
    CHECK(f!=INVALID_HANDLE_VALUE);
    if(!writeAll(f,csv,end)){CloseHandle(f);return 1;}
    CHECK(finishFile(f,L"Lamp.csv.part",L"Lamp.csv",FALSE));
    logLine(L"Fixed-depth daylight, night, eye poses and repeat render PASS\r\n");
    return 0;
}
static int stumbleScene(int *subject){
    setup(&p,0);
    p.frames=p.cut=p.night=p.fog=1;p.lightAngle=16;
    Vec start=vec(-.32f,-2.4f,0);
    CHECK(insertObject(&p,STREET,vec(0,0,0))==0);
    int wall=insertObject(&p,BOX,add(start,vec(.89f,1.65f,0)));
    p.obj[wall].size=vec(.14f,3.8f,1.52f);
    p.obj[wall].color=0xb3ab98;p.obj[wall].appearance=1;
    int index=insertObject(&p,ACTOR,start);
    *subject=index;
    p.obj[index].appearance=0;
    if(GetFileAttributesW(L"..\\Zhou-acting.ehp")!=INVALID_FILE_ATTRIBUTES){
        CHECK(loadProject(L"..\\Zhou-acting.ehp",&copy)&&copy.count==1&&copy.obj->type==ACTOR);
        copyLook(&p,index,&copy,0);p.drama.roles[index]=copy.drama.roles[0];
    }
    lstrcpyW(p.drama.direction,L"沿堤岸往前走。感到侧推时尝试站稳，够得到就扶住身边的矮墙，落地后缓一口气再起身。");
    p.profiles[index].physique=(Physique){72,104,98,91};
    CHECK(planWalk(&p,index,0,add(start,vec(0,5,0)),0));
    BOOL braced=FALSE;
    for(int n=0;n<10&&!braced;n++){
        copy=p;
        copy.obj[wall].base.position.x=start.x+.92f+.025f*n;
        BOOL ok=pushWalkingActor(&copy,index,36,DROP_RIGHT,6,TRUE);
        if(!ok||copy.drama.count!=2||!copy.routes[1].drop.rise)continue;
        static DropScene panel;
        prepareDrop(&panel,&copy,index,copy.drama.beats+1);
        const DropSample *last=dropAt(&panel,3*DROP_HZ);
        float palm=0;
        for(int t=1;t<3*DROP_HZ;t++)palm+=last[-t].palmWall[1]/DROP_HZ;
        if(palm>2&&last->pos[D_HEAD].z<.45f){
            p=copy;braced=TRUE;
            WCHAR detail[88];
            wsprintfW(detail,L"Stumble wall %d mm, palm impulse %d mNs\r\n",milli(p.obj[wall].base.position.x-start.x-.07f),milli(palm));logLine(detail);
        }
    }
    CHECK(braced);
    const Beat *b=p.drama.beats+1;
    p.frames=b->last+1+2*p.fps;p.cut=p.fog=p.night=p.frames;
    Vec rest=sub(b->to.position,start);
    WCHAR line[210];
    wsprintfW(line,L"Transition %d frames, fall %d stand %d @ (%d, %d), yaw %d, height %d build %d portrait %d\r\n",
        p.frames,b->first,b->last,milli(rest.x),milli(rest.y),(int)b->to.angle,p.profiles[index].shape.height,
        p.profiles[index].shape.build,p.profiles[index].photo!=0);logLine(line);
    Camera *c=p.cam;
    c->fov=41;c->pitch=-10;c->yaw=-150;
    for(int j=0;j<p.frames;j+=12){
        float y=j<b->first?walkAt(&p.routes->walk,j)->root.position.y:
            b->from.position.y-start.y+clamp((j-b->first)/24.f,0,1)*.46f;
        float up=clamp((j-b->first-105)/56.f,0,1);
        y+=up*(rest.y-y);
        float lower=clamp((j-b->first)/23.f,0,1)*(1-clamp((j-b->first-92)/50.f,0,1));
        float closer=clamp((j-b->last+5)/48.f,0,1);
        closer=closer*closer*(3-2*closer);
        Vec eye=add(start,vec(-1.55f,y+2.75f,1.47f));
        float yaw=c->yaw-19*closer,pitch=c->pitch-9.8f*lower+6.5f*closer;
        Vec end=add(b->to.position,vec(-.17f,.935f,1.57f*walkHeight(&p.routes->walk)));
        eye=mixV(eye,end,closer);
        CHECK(setKey(c->keys,&c->count,j,(Pose){eye,yaw,pitch},0)>=0);
    }
    c->eye=c->keys[0].pose.position;
    Camera *other=c+1;
    other->eye=add(start,vec(-1.1f,1.25f,5.35f));
    other->pitch=-76;other->fov=43;other->yaw=-90;
    CHECK(validProject(&p));return 0;
}
// The wall load is a mean and a peak over the preceding shutter interval.
// Heights, vertical reaction, tissue offsets and facial cues are point samples.
static BOOL stumbleReadings(int index){
    HANDLE file=CreateFileW(L"Stumble.csv.part",GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return FALSE;
    static const char columns[]="frame,phase,push_N,palm_mean_N,vertical_N,head_mm,hip_mm,reach_milli,guard_milli,pant_milli,breath_milli,jaw_milli,lids_milli,skin_um,cheek_um,palm_peak_N\r\n";
    BOOL ok=writeAll(file,columns,sizeof columns-1);
    const Beat *drop=p.drama.beats+1;
    // The rendering map rebases its boxes at the final standing mark.
    // Integrate forces in the original frame through the last substep.
    static DropScene physics;
    prepareDrop(&physics,&p,index,drop);
    float impulse=0;
    static Makeup makeup;
    U32 seed=bindMakeup(&makeup,&p,index,360)?(U32)makeup.frontId:(U32)p.obj[index].id;
    const LifeSample *life=lifeTrack(&p,index);
    for(int j=0;j<p.frames&&ok;j++){
        static Object actor;
        Pose mark=stagePose(&p,p.obj+index,j,&actor);
        Rig r={.cs=1,.shape=&p.profiles[index].shape};
        authoredCues(&r,&p,index,&actor,mark,j);
        const Expression *e=&r.expression;
        float lids=1-blinkAperture((float)j/p.fps,seed,actor.appearance)*(1-e->lidDrop);
        float chest=anatomyAt(e,j,p.fps,actor.appearance).breath;
        float push=0,palm=0,peak=0,vertical,head,hip,reach=0,guard,skin=0,cheek=0;
        int phase=0;
        if(j<drop->first){
            static StudyPose pose;
            capturePose(&r,&actor,mark,j,p.fps,&pose);
            const WalkFrame *f=walkAt(&p.routes->walk,j);
            push=f->body.push.x;vertical=f->body.load[0]+f->body.load[1];guard=f->startle;
            head=world(&pose.head,vec(0,-.016f,1.666f)).z;
            hip=(pose.motion.leg[0].hip.z+pose.motion.leg[1].hip.z)*.5f;
            for(int k=0;k<2;k++)for(int i=0;i<3;i++){
                Vec v=f->lag.side[k][i].skin;
                float length=root(dot(v,v));
                if(length>skin)skin=length;
            }
        }else{
            if(!r.drop||!r.drop->sample){ok=FALSE;break;}
            const DropSample *f=r.drop->sample;
            phase=1+f->phase;
            guard=f->guard;vertical=f->normal;head=f->pos[D_HEAD].z;
            hip=.5f*(f->pos[0].z+f->pos[1].z);skin=f->skinLag;
            reach=f->reach[1];cheek=root(dot(f->cheekLag,f->cheekLag));
            if(j>drop->first&&j<=drop->last){
                int ticks=DROP_HZ/p.fps;
                const DropSample *end=dropAt(&physics,(j-drop->first)*ticks);
                for(int t=0;t<ticks;t++){
                    float load=end[-t].palmWall[1];
                    palm+=load/ticks;if(load>peak)peak=load;
                }
                if(peak>4200||(phase==1+RISE_BALANCE&&peak>0)){ok=FALSE;break;}
                impulse+=palm/p.fps;
            }
        }
        WCHAR line[256];char row[256];
        int n=wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
            j,phase,rounded(push),rounded(palm),rounded(vertical),milli(head+mark.position.z),milli(hip+mark.position.z),
            milli(reach),milli(guard),milli(life[j].pant),milli(chest),milli(e->jaw),milli(lids),
            rounded(skin*1e6f),rounded(cheek*1e6f),rounded(peak));
        for(int k=0;k<n;k++)row[k]=(char)line[k];
        ok=writeAll(file,row,(U32)n);
    }
    if(ok&&impulse>2&&impulse<60)return finishFile(file,L"Stumble.csv.part",L"Stumble.csv",FALSE);
    CloseHandle(file);return FALSE;
}
// Inspect the same performance from three angles. Only the camera on the
// scratch project changes. No blink, jaw, focus or lighting overrides.
static int identityViews(int index,BOOL preview){
    enum { SIDE=448 };
    static const int angle[]={0,41,-68};
    copy=p;
    Camera *c=copy.cam;
    c->count=0;c->mode=FREE;c->fov=30;c->pitch=-1.5f;
    int standing=p.drama.beats[1].last;
    CHECK(p.fps==24&&p.frames==standing+49);
    for(int frame=standing+1;frame<p.frames;frame++){
        int delay=frame-standing;
        if(preview&&delay!=12&&delay!=25&&delay!=41)continue;
        static Object actor;
        Pose mark=stagePose(&p,p.obj+index,frame,&actor);
        Rig r={.cs=1,.shape=&p.profiles[index].shape};
        authoredCues(&r,&p,index,&actor,mark,frame);
        CHECK(r.drop&&r.drop->sample);
        const DropSample *f=r.drop->sample;
        Vec center=add(mark.position,turn(f->pos[D_HEAD],mark.angle));
        float yaw=mark.angle+stageHeading(vec(0,0,0),f->head.front,0);
        for(int v=0;v<COUNT(angle);v++){
            c->eye=add(center,turn(vec(0,.655f,.017f),yaw+angle[v]));
            c->yaw=yaw+angle[v]+180;
            render(&s,&copy,frame,0,SIDE,SIDE);
            int hits=0;
            for(int i=0;i<SIDE*SIDE;i++)hits+=s.ids[i]==p.obj[index].id;
            CHECK(hits>SIDE*SIDE/6&&s.ids[(SIDE/2)*(SIDE+1)]==p.obj[index].id);
            CHECK(checkCervical(frame,p.profiles[index].photo!=0));
            WCHAR path[48];wsprintfW(path,L"Face-%03d-%02d.jpg",frame,angle[v]<0?-angle[v]:angle[v]);
            CHECK(saveStill(path,SIDE,SIDE));
        }
    }
    logLine(preview?L"Stumble 3 x 3 portrait views PASS\r\n":L"Stumble 48 x 3 portrait views PASS\r\n");
    return 0;
}
// Hold the camera on the head and upper chest across the solver change.
// The performance, global light and body's actual rotation are untouched.
static int contactViews(int index){
    enum { W=768,H=432 };
    copy=p;
    Camera *c=copy.cam;
    c->count=0;c->mode=FREE;c->fov=39;c->pitch=-20;
    Vec offset=vec(-.47f,.83f,.22f);
    c->yaw=stageHeading(offset,vec(0,0,0),0);
    for(int frame=35;frame<=58;frame++){
        static Object actor;
        Pose mark=stagePose(&p,p.obj+index,frame,&actor);
        Rig r={.cs=1,.shape=&p.profiles[index].shape};
        authoredCues(&r,&p,index,&actor,mark,frame);
        Vec center;
        if(r.drop&&r.drop->sample)center=add(mark.position,turn(r.drop->sample->pos[D_HEAD],mark.angle));
        else{
            static StudyPose study;
            capturePose(&r,&actor,mark,frame,p.fps,&study);
            center=add(mark.position,turn(world(&study.head,vec(0,-.016f,1.666f)),mark.angle));
        }
        c->eye=add(center,offset);
        render(&s,&copy,frame,0,W,H);
        CHECK(checkCervical(frame,p.profiles[index].photo!=0));
        int hits=0;
        for(int j=0;j<W*H;j++)hits+=s.ids[j]==p.obj[index].id;
        CHECK(hits>W*H/24&&s.ids[(H/3)*W+W/2]==p.obj[index].id);
        WCHAR path[48];wsprintfW(path,L"Contact-%03d.jpg",frame);
        CHECK(saveStill(path,W,H));
    }
    logLine(L"24 head and shoulder views through contact PASS\r\n");
    return 0;
}
static int stumbleFilm(BOOL preview){
    U64 start=ticks();
    int index;
    CHECK(!stumbleScene(&index));
    enum {W=960,H=540};
    CHECK(saveProject(L"Stumble.ehp",&p)&&stumbleReadings(index));
    if(!preview)CHECK(openMovie(&movie,L"Stumble.avi",&p,W,H));
    U32 stitch=0;
    static U32 hash[MAX_FRAMES];
    static const int stills[]={0,35,40,41,44,49,60,72,85,100,116,135,155,170,188,208,226,250};
    for(int j=0;j<p.frames;j++){
        BOOL still=FALSE;
        for(int k=0;k<COUNT(stills);k++)if(j==stills[k])still=TRUE;
        if(preview&&!still)continue;
        render(&s,&p,j,0,W,H);
        int top=H,bottom=-1,left=W,right=-1;
        for(int y=0;y<H;y++)for(int x=0;x<W;x++)if(s.ids[y*W+x]==p.obj[index].id){
            top=minI(top,y);bottom=maxI(bottom,y);left=minI(left,x);right=maxI(right,x);
        }
        if(top<4||bottom-top<80||left<4||right>=W-4||(j<=p.drama.beats[1].last&&bottom>=H-4)){
            WCHAR note[120];
            wsprintfW(note,L"Bounds at %d: %d %d %d %d\r\n",j,left,top,right,bottom);logLine(note);
            if(!preview)pauseMovie(&movie);
            return 1;
        }
        if(!checkContactMesh(&stitch,!j)||!checkCervical(j,p.profiles[index].photo!=0)){
            WCHAR note[72];wsprintfW(note,L"FAILED contact mesh frame %d\r\n",j);logLine(note);
            if(!preview)pauseMovie(&movie);
            return 1;
        }
        if(still)CHECK(takeStill(j,W,H));
        if(preview)continue;
        hash[j]=digest(s.pixels,W*H*4);
        if(!appendMovie(&movie,s.pixels)){pauseMovie(&movie);return 1;}
    }
    if(preview)return identityViews(index,TRUE)||contactViews(index);
    CHECK(finishMovie(&movie)&&checkMovie(L"Stumble.avi",W,H,p.fps,p.frames));
    clearTextureCache();
    CHECK(loadProject(L"Stumble.ehp",&copy));
    render(&s,&copy,p.drama.beats[1].first+4,1,W,H);
    int visible=0;
    for(int j=0;j<W*H;j++)visible+=s.ids[j]==p.obj[index].id;
    CHECK(visible>1000);
    for(int k=COUNT(stills)-1;k>=0;k--){
        int j=stills[k];
        render(&s,&copy,j,0,W,H);
        CHECK(hash[j]==digest(s.pixels,W*H*4));
    }
    logLine(L"Stumble framing, second camera and 18 reverse seeks after reload PASS\r\n");
    CHECK(!identityViews(index,FALSE));
    WCHAR time[80];wsprintfW(time,L"Stumble film and portraits %u ms\r\n",(U32)(ticks()-start));logLine(time);
    return contactViews(index);
}
static int walkTake(BOOL crossing,BOOL continuous,BOOL autonomy){
    enum { W=960,H=540 };
    setup(&p,0);
    p.frames=p.cut=p.night=p.fog=1;p.lightAngle=16;
    Vec start=autonomy?vec(.20f,-2,0):continuous?vec(.12f,-1.90f,0):crossing?vec(.35f,-1.45f,0):vec(-.90f,2.50f,0);
    CHECK(insertObject(&p,STREET,vec(0,0,0))==0);
    // The shared surface buffers still contain the last actor at audit time.
    if(crossing){
        CHECK(insertObject(&p,ACTOR,add(start,vec(-2.1f,2.6f,0)))==1);
        p.obj[1].appearance=1;
    }
    int index=insertObject(&p,ACTOR,start);
    CHECK(index==(crossing?2:1));
    p.obj[index].appearance=0;
    if(GetFileAttributesW(L"..\\Zhou-acting.ehp")!=INVALID_FILE_ATTRIBUTES){
        CHECK(loadProject(L"..\\Zhou-acting.ehp",&copy));
        CHECK(copy.count==1&&copy.obj[0].type==ACTOR&&copy.profiles[0].photo);
        copyLook(&p,index,&copy,0);p.drama.roles[index]=copy.drama.roles[0];
    }else logLine(L"Walking with the built-in actor without photo\r\n");
    WalkPlan freePlan;
    const WalkPlan *route=&p.routes->walk;
    WCHAR note[140];
    if(autonomy){
        CHECK(autonomyScene(index,start,&freePlan));
        wsprintfW(note,L"Autonomy %d frames, %d contacts, settle %d, greet %d\r\n",
            p.frames,route->count,p.drama.beats->last,p.drama.beats[1].first);logLine(note);
    }else if(continuous){
        lstrcpyW(p.drama.direction,L"经过咖啡馆，继续沿着步道往前走，到树荫下停稳。");
        copy=p;
        CHECK(planWalk(&copy,index,0,vec(-1.18f,1.8f,0),-1));
        freePlan=copy.routes->walk;
        CHECK(promenade(&p,index));
        wsprintfW(note,L"Continuous %d frames, %d landings through the cafe waypoint\r\n",p.frames,route->count);
        logLine(note);
        Camera *c=p.cam;
        c->fov=41;c->yaw=127;c->pitch=-10.4f;
        for(int j=0;j<p.frames;j+=14){
            Vec aim=walkAt(route,j)->root.position;
            c->eye=add(start,vec(2.36f+aim.x,1.8f+aim.y,1.46f));
            CHECK(setKey(c->keys,&c->count,j,(Pose){c->eye,c->yaw,c->pitch},0)>=0);
        }
        c->eye=c->keys[0].pose.position;
    }else if(crossing){
        CHECK(crossingScene(start,index,&freePlan));
    }else{
        lstrcpyW(p.drama.direction,L"走到三米四外的路面，经过矮台、椅子和积水，在目标处停稳。");
        int curb=insertObject(&p,BOX,add(start,vec(0,.77f,0)));
        p.obj[curb].size=vec(2.4f,.91f,.12f);p.obj[curb].color=0xb4a690;
        int chair=insertObject(&p,CHAIR,add(start,vec(0,1.65f,0)));
        p.obj[chair].base.angle=25;
        int tile=insertObject(&p,GROUND,add(start,vec(0,3.f,0)));
        p.obj[tile].size=vec(2.6f,.82f,1);p.obj[tile].appearance=1;p.obj[tile].color=0x7f878a;
        CHECK(planWalk(&p,index,0,add(start,vec(0,3.4f,0)),0));
        int wet=0,raised=0,lateral=0;
        for(int j=0;j<route->count;j++){
            Landing a=route->goal[j];
            wet+=!!(a.surface&WET_SHOE);raised+=a.z==120;
            lateral=maxI(lateral,maxI(a.x,-a.x));
        }
        wsprintfW(note,L"Walking %d frames, %d landings, %d raised, %d wet, lateral extent %d mm\r\n",
            p.frames,route->count,raised,wet,lateral);logLine(note);
        CHECK(raised&&wet&&lateral>600);
        Camera *c=p.cam;
        c->fov=48;c->yaw=108;c->pitch=-11;
        for(int j=0;j<p.frames;j+=20){
            Vec aim=walkAt(route,j)->root.position;
            c->eye=add(start,vec(2.55f+.90f*aim.x,.84f+aim.y,1.50f));
            CHECK(setKey(c->keys,&c->count,j,(Pose){c->eye,c->yaw,c->pitch},0)>=0);
        }
        c->eye=c->keys[0].pose.position;
    }
    p.cam[1].eye=add(start,vec(1.52f,1.7f,5.3f));
    p.cam[1].pitch=-78;p.cam[1].yaw=90;p.cam[1].fov=42;
    if(continuous||autonomy){
        Camera *top=p.cam+1;
        top->pitch=-70;top->fov=43;
        for(int j=0;j<p.frames;j+=14){
            Vec aim=walkAt(route,j)->root.position;
            top->eye=add(start,vec(1.4f+aim.x,aim.y,4.55f));
            CHECK(setKey(top->keys,&top->count,j,(Pose){top->eye,top->yaw,top->pitch},0)>=0);
        }
        top->eye=top->keys[0].pose.position;
    }
    CHECK(validProject(&p)&&saveProject(L"Walk.ehp",&p));
    CHECK(walkReadings(route,(crossing||continuous||autonomy)?&freePlan:NULL,continuous,autonomy));
    CHECK(openMovie(&movie,L"Walk.avi",&p,W,H));
    static U32 hash[MAX_FRAMES];
    for(int j=0;j<p.frames;j++){
        render(&s,&p,j,0,W,H);
        int top=H,bottom=-1,left=W,right=-1;
        for(int y=0;y<H;y++)for(int x=0;x<W;x++)if(s.ids[y*W+x]==p.obj[index].id){
            top=minI(top,y);bottom=maxI(bottom,y);left=minI(left,x);right=maxI(right,x);
        }
        if(top<6||bottom>=H-6||bottom-top<(crossing?H/3:H/2)||left<6||right>=W-6||!checkDenseSurface(!j)){
            wsprintfW(note,L"Walking framing or surface error at %d: bounds %d %d %d %d\r\n",
                j,left,top,right,bottom);logLine(note);pauseMovie(&movie);return 1;
        }
        hash[j]=digest(s.pixels,W*H*4);
        if(!appendMovie(&movie,s.pixels)){pauseMovie(&movie);return 1;}
    }
    CHECK(finishMovie(&movie)&&checkMovie(L"Walk.avi",W,H,p.fps,p.frames));
    clearTextureCache();
    CHECK(loadProject(L"Walk.ehp",&copy));
    render(&s,&copy,p.frames/3,1,W,H);
    int visible=0;
    for(int j=0;j<W*H;j++)visible+=s.ids[j]==p.obj[index].id;
    CHECK(visible>1000);
    for(int i=12;i>=0;i--){
        int j=i*(p.frames-1)/12;
        render(&s,&copy,j,0,W,H);
        CHECK(hash[j]==digest(s.pixels,W*H*4));
    }
    logLine(L"Walking framing, surface and 13 reverse seeks after reload PASS\r\n");
    return 0;
}
static BOOL balanceReadings(int index){
    static const char columns[]="frame,level,tick,push_N,advance_mm,height_mm,velocity_mm_s,lean_mrad,pressure_mm,"
        "left_N,right_N,left_lift_mm,right_lift_mm,steps,activation_permille,left_quad_N,right_quad_N,left_ankle_Nm,right_ankle_Nm\r\n";
    HANDLE file=CreateFileW(L"Balance.csv.part",GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return FALSE;
    BOOL ok=writeAll(file,columns,sizeof columns-1);
    const Shape *shape=&p.profiles[index].shape;
    float w=shape->build?.96f*(shape->build*.01f):(p.obj[index].appearance?.91f:1);
    float h=shape->height?shape->height/180.f:(p.obj[index].appearance?.949f:1);
    for(int i=0;i<3&&ok;i++){
        const Beat *b=p.drama.beats+i;
        float peak=0;
        for(int j=b->first;j<=b->last&&ok;j++){
            const BalanceFrame *a=balanceAt(b,p.routes+i,j,p.fps,w,h);
            const MuscleBank *bank=a->field.bank;
            if(a->velocity.y>peak)peak=a->velocity.y;
            WCHAR line[224];char row[224];
            int n=wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
                j,i+1,(j-b->first)*BALANCE_HZ/p.fps,(int)(a->push.y+.5f),
                (int)(1000*a->com.y),(int)(1000*a->com.z),(int)(1000*a->velocity.y),(int)(-1000*a->trunk.x),
                (int)(1000*a->pressure.y),(int)(a->load[0]+.5f),(int)(a->load[1]+.5f),
                (int)(1000*a->foot[0].z+.5f),(int)(1000*a->foot[1].z+.5f),a->steps,(int)(1000*a->response+.5f),
                (int)bank[0].path[VASTI].force,(int)bank[1].path[VASTI].force,
                (int)bank[0].moment[ANKLE_FLEX],(int)bank[1].moment[ANKLE_FLEX]);
            for(int k=0;k<n;k++)row[k]=(char)line[k];
            ok=writeAll(file,row,(U32)n);
            if(j==b->last){
                wsprintfW(line,L"Forward level %d, peak %d mm/s, %d steps, mark %d mm, final %d mm/s\r\n",i+1,
                    (int)(1000*peak),a->steps,(int)(1000*(b->to.position.y-b->from.position.y)),
                    (int)(1000*root(dot(a->velocity,a->velocity))));
                logLine(line);
            }
        }
    }
    if(ok)return finishFile(file,L"Balance.csv.part",L"Balance.csv",FALSE);
    CloseHandle(file);return FALSE;
}
static int balanceTake(void){
    enum { W=640,H=540,SPAN=BALANCE_SECONDS*24+1,N=SPAN*3 };
    setup(&p,0);
    p.frames=p.cut=p.night=p.fog=N;
    p.lightAngle=16;
    CHECK(insertObject(&p,STREET,vec(0,0,0))==0);
    int index=insertObject(&p,ACTOR,vec(-.80f,3.50f,0));
    CHECK(index==1);
    if(GetFileAttributesW(L"..\\Zhou-acting.ehp")!=INVALID_FILE_ATTRIBUTES){
        CHECK(loadProject(L"..\\Zhou-acting.ehp",&copy));
        CHECK(copy.count==1&&copy.obj[0].type==ACTOR&&copy.profiles[0].photo);
        copyLook(&p,index,&copy,0);
        p.drama.roles[index]=copy.drama.roles[0];
    }else logLine(L"Forward using built-in actor without photo\r\n");
    lstrcpyW(p.drama.direction,L"原地站立，依次承受向前的轻推、中推、重推。每次稳定后，从新站位接着排练。");
    Camera *c=p.cam;
    c->fov=46;c->yaw=120;c->pitch=-6.8f;
    for(int i=0;i<3;i++){
        int first=i*SPAN;
        CHECK(planBalance(&p,index,first,DROP_FRONT,i+1));
        Vec start=p.drama.beats[i].from.position;
        c->eye=add(start,vec(2.21f,1.40f,1.24f));
        CHECK(setKey(c->keys,&c->count,first,(Pose){c->eye,c->yaw,c->pitch},1)>=0);
    }
    p.cam[1]=*c;
    CHECK(validProject(&p)&&saveProject(L"Balance.ehp",&p));
    CHECK(balanceReadings(index));
    CHECK(openMovie(&movie,L"Balance.avi",&p,W,H));
    U32 hash[N];
    for(int j=0;j<N;j++){
        render(&s,&p,j,0,W,H);
        int top=H,bottom=-1,left=W,right=-1;
        for(int y=0;y<H;y++)for(int x=0;x<W;x++)if(s.ids[y*W+x]==p.obj[index].id){
            top=minI(top,y);bottom=maxI(bottom,y);left=minI(left,x);right=maxI(right,x);
        }
        if(top<6||bottom>=H-6||bottom-top<H/2||left<6||right>=W-6||!checkDenseSurface(!j)){
            WCHAR msg[128];wsprintfW(msg,L"Forward framing or surface error at %d: bounds %d %d %d %d\r\n",
                j,left,top,right,bottom);logLine(msg);pauseMovie(&movie);return 1;
        }
        hash[j]=digest(s.pixels,W*H*4);
        if(!appendMovie(&movie,s.pixels)){pauseMovie(&movie);return 1;}
    }
    CHECK(finishMovie(&movie)&&checkMovie(L"Balance.avi",W,H,p.fps,N));
    clearTextureCache();
    CHECK(loadProject(L"Balance.ehp",&copy));
    const int seek[]={0,14,19,25,32,48,SPAN-1};
    for(int i=2;i>=0;i--)for(int k=COUNT(seek)-1;k>=0;k--){
        int j=i*SPAN+seek[k];
        render(&s,&copy,j,0,W,H);
        CHECK(hash[j]==digest(s.pixels,W*H*4));
    }
    logLine(L"Forward 291 framed poses and 21 reverse seeks after reload PASS\r\n");
    return 0;
}
static int movementTake(const WCHAR *stem,BOOL stride){
    enum { W=960,H=540,N=168 };
    WCHAR path[64],clip[64];
    wsprintfW(path,L"..\\%s-acting.ehp",stem);
    logLine(path);logLine(L"\r\n");
    BOOL source=GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES;
    if(source||!stride){
        CHECK(loadProject(path,&copy));
        CHECK(copy.count==1&&copy.obj[0].type==ACTOR&&copy.profiles[0].photo);
    }else logLine(L"Stride: using the built-in actor without a photo\r\n");
    setup(&p,0);
    p.frames=p.cut=p.night=p.fog=N;
    p.lightAngle=16;
    p.cam[0].eye=vec(3.24f,4.26f,1.16f);
    p.cam[0].yaw=90;p.cam[0].pitch=-4;p.cam[0].fov=33;
    p.cam[1]=p.cam[0];
    Vec start=vec(-.54f,2.92f,0);
    CHECK(insertObject(&p,STREET,vec(0,0,0))==0);
    int chair=insertObject(&p,CHAIR,start),index=insertObject(&p,ACTOR,start);
    CHECK(chair==1&&index==2);
    if(source){
        copyLook(&p,index,&copy,0);
        p.drama.roles[index]=copy.drama.roles[0];
    }
    lstrcpyW(p.drama.direction,L"从码头的椅子上起身，沿石板路向前走几步，停下，转身望向水面。");
    Object *o=p.obj+index;
    p.prior[index].seat=p.obj[chair].id;
    p.prior[index].cushion=.465f;
    Pose rise=o->base,stop=o->base,look;
    rise.position.y+=.94f;stop.position.y+=2.68f;
    look=stop;look.angle=-72;
    int id=o->id;
    Beat *take=p.drama.beats;
    take[0]=(Beat){id,0,STAND_UP,18,62,o->base,rise};
    take[1]=(Beat){id,0,APPROACH,63,108,rise,stop};
    take[2]=(Beat){id,0,FACE_ACTOR,120,N-1,stop,look};
    p.drama.count=3;
    if(stride){
        lstrcpyW(p.drama.direction,L"在码头从椅子上起身，向前走，跑过石板路，停下，转身招手。");
        rise.position.y=start.y+1.76f;stop.position.y=start.y+5.55f;look.position=stop.position;
        take[0].to=rise;
        take[1]=(Beat){id,0,APPROACH,63,101,rise,stop};
        take[2]=(Beat){id,0,FACE_ACTOR,108,132,stop,look};
        take[3]=(Beat){id,0,GREET,133,N-1,look,look};
        p.drama.count=4;
        // Track inside the row of waterfront trees at x = 2.8 m.
        Camera *c=p.cam;
        c->eye.x=2.13f;c->fov=46;c->pitch=-5.5f;
        const int frames[]={0,35,61,68,96,104,N-1};
        const float track[]={.58f,.58f,2.06f,2.37f,4.80f,5.48f,5.48f};
        for(int i=0;i<COUNT(frames);i++){
            Pose a={c->eye,c->yaw,c->pitch};
            a.position.y=start.y+track[i];
            CHECK(setKey(c->keys,&c->count,frames[i],a,0)>=0);
        }
        p.cam[1]=*c;
        CHECK(validProject(&p));
        CHECK(strideReadings(index));
    }
    CHECK(sittingAt(&p,id,0,NULL)==1&&sittingAt(&p,id,62,NULL)==0);
    wsprintfW(path,L"%s-movement.ehp",stem);
    wsprintfW(clip,L"%s-movement.avi",stem);
    CHECK(saveProject(path,&p));
    static Movie study;
    WCHAR side[64];wsprintfW(side,L"%s-structure.avi",stem);
    CHECK(openMovie(&movie,clip,&p,W,H));
    CHECK(openMovie(&study,side,&p,STRIP_WIDTH,H));
    U32 *strip=allocate(STRIP_WIDTH*H*sizeof(U32));
    U32 poses[N];
    U32 hash[N];
    for(int j=0;j<N;j++){
        render(&s,&p,j,0,W,H);
        if(stride&&!checkDenseSurface(!j)){
            WCHAR msg[96];wsprintfW(msg,L"Stride: surface check failed at %d\r\n",j);logLine(msg);
            pauseMovie(&movie);pauseMovie(&study);release(strip);return 1;
        }
        // Catch viewport clipping even between the reverse seek samples.
        int top=H,bottom=-1;
        for(int y=0;y<H;y++){
            const int *row=s.ids+y*W;
            for(int x=0;x<W;x++)if(row[x]==id){
                if(x<8||x>=W-8){pauseMovie(&movie);return 1;}
                top=minI(top,y);bottom=y;
            }
        }
        if(top<8||bottom>=H-8||bottom-top<H/2){
            WCHAR issue[96];wsprintfW(issue,L"Actor outside view at %d: top %d bottom %d\r\n",j,top,bottom);
            pauseMovie(&movie);pauseMovie(&study);release(strip);logLine(issue);return 1;
        }
        hash[j]=digest(s.pixels,W*H*4);
        if(!appendMovie(&movie,s.pixels)){pauseMovie(&movie);return 1;}
        if(!movementStudy(&p,index,j,strip)){
            WCHAR issue[72];wsprintfW(issue,L"Study clipped at frame %d\r\n",j);logLine(issue);
            pauseMovie(&movie);pauseMovie(&study);release(strip);return 1;
        }
        poses[j]=digest(strip,STRIP_WIDTH*H*4);
        CHECK(appendMovie(&study,strip));
    }
    CHECK(finishMovie(&movie)&&checkMovie(clip,W,H,p.fps,N));
    CHECK(finishMovie(&study)&&checkMovie(side,STRIP_WIDTH,H,p.fps,N));
    clearTextureCache();
    CHECK(loadProject(path,&copy));
    static const int sample[]={0,29,45,61,71,82,94,108,118,140,N-1};
    for(int k=COUNT(sample)-1;k>=0;k--){
        int j=sample[k];
        render(&s,&copy,j,0,W,H);
        CHECK(hash[j]==digest(s.pixels,W*H*4));
        WCHAR image[64];wsprintfW(image,L"%s-movement-%d.bmp",stem,j);
        if(!stride)CHECK(bitmap(image,W,H,s.pixels));
        CHECK(movementStudy(&copy,index,j,strip));
        CHECK(poses[j]==digest(strip,STRIP_WIDTH*H*4));
        wsprintfW(image,L"%s-structure-%d.bmp",stem,j);
        if(!stride)CHECK(bitmap(image,STRIP_WIDTH,H,strip));
    }
    release(strip);
    if(stride)logLine(L"Stride: full image and anatomy replay matched at 11 reverse seeks\r\n");
    else logLine(L"Seated start, rise, walk, stop, turn and reverse seek PASS\r\n");
    return 0;
}
static int checkAnatomy(void){
    setup(&p,0);
    int i=insertObject(&p,ACTOR,vec(0,0,0));
    Inspection view={0,-1,0,0,0,1};
    for(int part=0;part<PART_COUNT;part++){
        view.visible=PART_BIT(part);view.selected=part;
        inspectBody(&s,&p,i,0,view,320,320);
        int seen=0;
        for(int j=0;j<320*320;j++)if(s.depth[j]){
            CHECK(s.ids[j]==part+1);seen++;
        }
        if(seen<32){
            logLine(partNames[part]);logLine(L" has no visible geometry\r\n");return 1;
        }
        if(argument(L"--study")){
            WCHAR name[48];wsprintfW(name,L"Part-%02d.bmp",part);
            CHECK(bitmap(name,320,320,s.pixels));
        }
    }
    view.selected=-1;view.visible=ORGAN_MASK;
    inspectBody(&s,&p,i,0,view,384,512);
    U32 start=digest(s.depth,384*512*4);
    inspectBody(&s,&p,i,5,view,384,512);
    CHECK(start!=digest(s.depth,384*512*4));
    view.explode=1;
    inspectBody(&s,&p,i,0,view,384,512);
    CHECK(start!=digest(s.depth,384*512*4));
    view.explode=0;
    inspectBody(&s,&p,i,0,view,384,512);
    CHECK(start==digest(s.depth,384*512*4));
    logLine(L"Every part visible alone, organ motion, disassembly and exact reassembly PASS\r\n");
    // The camera stays actor-relative. Translation alone cannot make a
    // static layer pass this test. Require the standing mode to stay still.
    Object *o=p.obj+i;
    o->walk=1;o->count=2;
    o->keys[0]=(Key){0,0,o->base};o->keys[1]=(Key){72,0,o->base};
    o->keys[1].pose.position.y+=3;
    static const int links[]={ARM_BONES,ARM_MUSCLE,LEG_BONES,LEG_MUSCLE,SPINE,PELVIS};
    for(int j=0;j<COUNT(links);j++){
        view=(Inspection){PART_BIT(links[j]),links[j],0,-72,0,1,TRUE};
        inspectBody(&s,&p,i,15,view,256,320);
        U32 pose=digest(s.depth,256*320*4);
        inspectBody(&s,&p,i,25,view,256,320);
        CHECK(pose!=digest(s.depth,256*320*4));
        view.follow=FALSE;
        inspectBody(&s,&p,i,15,view,256,320);
        U32 rest=digest(s.depth,256*320*4);
        inspectBody(&s,&p,i,25,view,256,320);
        CHECK(rest==digest(s.depth,256*320*4)&&rest!=pose);
        view.follow=TRUE;view.explode=1;
        inspectBody(&s,&p,i,25,view,256,320);
        view.explode=0;
        inspectBody(&s,&p,i,15,view,256,320);
        CHECK(pose==digest(s.depth,256*320*4));
    }
    logLine(L"Following limb layers, reference pose and reverse seek PASS\r\n");
    return 0;
}
int tests(void){
    if(argument(L"--walk-check")){CHECK(walkTests());return intentTests();}
    if(argument(L"--forward-check")||argument(L"--forward-grid")){
        return balanceTracks();
    }
    if(argument(L"--stride-check")){
        CHECK(crossingTests());
        CHECK(motionTestCases());
        CHECK(spineTests());
        CHECK(fibreTests());
        CHECK(softTests());
        CHECK(solidTests());
        logLine(L"Stride controls PASS\r\n");
        return 0;
    }
    WCHAR name[256],msg[256];
    BOOL demo=argument(L"--demo");
    wsprintfW(name,L"%s-%08X-%08X",demo?L"demo":L"test",GetCurrentProcessId(),GetTickCount());
    if(!argument(L"--drop-check")){
        if(!CreateDirectoryW(name,NULL)||!SetCurrentDirectoryW(name))return 2;
        logLine(name);logLine(L"\r\n");
    }
    MEMORYSTATUSEX memory={0};
    memory.dwLength=sizeof memory;
    CHECK(GlobalMemoryStatusEx(&memory));
    wsprintfW(msg,L"Host physical %u MiB, available %u MiB\r\n",
        (U32)(memory.ullTotalPhys>>20),(U32)(memory.ullAvailPhys>>20));logLine(msg);
    if(argument(L"--portrait-study")||argument(L"--portrait-study-refs")||argument(L"--portrait-motion")){
        initSurface(&s);
        CHECK(reliefTest()&&cheekVolumeTest());
        CHECK(craniumTest()&&hairLayerTest());
        return portraitStudy(argument(L"--portrait-study-refs"),argument(L"--portrait-motion"));
    }
    if(argument(L"--relight")){
        initSurface(&s);
        CHECK(exposureTest()&&skinTransportTest()&&globeTest());
        CHECK(muscleTest()&&tissueTest()&&cervicalTest()&&collarTest());
        CHECK(craniumTest()&&hairLayerTest());
        return lampStudy();
    }
    if(argument(L"--stumble-preview")||argument(L"--stumble")){
        initSurface(&s);return stumbleFilm(argument(L"--stumble-preview"));
    }
    if(argument(L"--walk")||argument(L"--crossing")||argument(L"--continuous")||argument(L"--autonomy")){
        initSurface(&s);
        BOOL autonomy=argument(L"--autonomy"),continuous=!autonomy&&argument(L"--continuous");
        return walkTake(!autonomy&&!continuous&&argument(L"--crossing"),continuous,autonomy);
    }
    if(argument(L"--forward")){
        initSurface(&s);
        return balanceTake();
    }
    if(argument(L"--stride")){
        initSurface(&s);
        return movementTake(L"Zhou",TRUE);
    }
    CHECK(solidTests());
    CHECK(volumeDropTests());
    CHECK(dropTests());
    CHECK(riseTests());
    CHECK(envelopeTests());
    CHECK(cervicalTest()&&collarTest());
    CHECK(craniumTest()&&hairLayerTest());
    CHECK(!checkDropTrack(24,DROP_FRONT,180,3));
    CHECK(!checkDropTrack(25,DROP_BACK,165,2));
    CHECK(!checkDropTrack(30,DROP_LEFT,188,1));
    CHECK(!checkDropTrack(24,DROP_RIGHT,174,3));
    CHECK(!checkRiseTrack(24,DROP_FRONT,180));
    CHECK(!checkRiseTrack(25,DROP_BACK,165));
    CHECK(!checkRiseTrack(30,DROP_LEFT,188));
    CHECK(!checkRiseTrack(24,DROP_RIGHT,174));
    logLine(L"Directional falls, support, joint alignment, wet ground and reverse seeks PASS\r\n");
    if(argument(L"--drop-check"))return 0;
    CHECK(shoulderTestCases());
    CHECK(sleeveTestCases());
    CHECK(jacketTestCases());
    logLine(L"Scapular glide, socket tracking, deltoid and neck stretch PASS\r\n");
    if(argument(L"--reach"))return reachTest();
    initSurface(&s);
    if(argument(L"--rise-preview")||argument(L"--rise"))return tumbleFilm(&s,argument(L"--rise-preview"),TRUE)?0:1;
    if(argument(L"--tumble-preview")||argument(L"--tumble"))return tumbleFilm(&s,argument(L"--tumble-preview"),FALSE)?0:1;
    CHECK(!checkFall(24,1,180,3,TRUE));
    CHECK(!checkFall(25,0,165,3,TRUE));
    CHECK(!checkFall(30,1,188,3,TRUE));
    CHECK(!checkFall(24,0,180,2,FALSE));
    if(argument(L"--fall-preview"))return fallFilm(&s,TRUE)?0:1;
    CHECK(motionTestCases());
    CHECK(spineTests());
    CHECK(contactGeometryTests());
    CHECK(!checkCrossing(24,0,.46f));
    CHECK(!checkCrossing(25,37,.49f));
    CHECK(!checkCrossing(30,-90,.42f));
    CHECK(!checkCrossing(24,0,.77f));
    CHECK(!checkRestingContact());
    logLine(L"Capsule sweep, pivot, rest, separation and reversed contact order PASS\r\n");
    CHECK(loadTests());
    CHECK(gripTests());
    CHECK(softTests());
    CHECK(haulRouteTests());
    CHECK(rigidTests());
    CHECK(flightTests());
    CHECK(skidTests());
    CHECK(!checkSpotRequest());
    CHECK(!checkSkid(24,0,TRUE,FALSE,.94f,180,170));
    CHECK(!checkSkid(25,37,TRUE,TRUE,.94f,180,170));
    CHECK(!checkSkid(30,-90,FALSE,FALSE,.94f,180,170));
    CHECK(!checkSkid(24,0,TRUE,FALSE,1.7f,180,170));
    CHECK(!checkSkid(30,90,TRUE,FALSE,1.05f,190,169));
    CHECK(!checkSkid(25,175,TRUE,FALSE,.92f,161,185));
    logLine(L"Free box rotation, swept floor contact, friction and rest PASS\r\n");
    CHECK(slipTests());
    CHECK(dynamicsTests());
    CHECK(!balanceTracks());
    CHECK(!intentTests());
    CHECK(walkTests());
    logLine(L"Spatial momentum, delayed antagonists, preparation, grounded recovery and finger force limits PASS\r\n");
    CHECK(braceDynamicsTests());
    for(int event=PARTNER_PUSH;event<=OFF_AXIS_HIT;event++){
        for(int level=1;level<=3;level++)CHECK(checkEffort(event,level,0,24,0,180,170)==0);
        CHECK(checkEffort(event,3,1,24,1,180,170)==0);
        CHECK(checkEffort(event,3,0,25,1,182,156)==0);
        CHECK(checkEffort(event,3,1,30,1,165,193)==0);
    }
    for(int event=PARTNER_PUSH;event<=PREPARED_PUSH;event++){
        CHECK(checkBrace(24,0,180,170,TRUE,FALSE,event,0)==0);
        CHECK(checkBrace(30,112,165,193,TRUE,FALSE,event,1)==0);
        CHECK(checkBrace(25,-36,182,156,TRUE,TRUE,event,0)==0);
    }
    CHECK(checkBalanceSignal()==0);
    for(int slick=0;slick<=1;slick++){
        CHECK(checkBrace(24,0,180,170,TRUE,slick,0,0)==0);
        CHECK(checkBrace(25,37,170,180,TRUE,slick,0,0)==0);
        CHECK(checkBrace(30,-90,182,156,TRUE,slick,0,0)==0);
        CHECK(checkBrace(30,112,165,193,TRUE,slick,0,0)==0);
    }
    CHECK(checkBrace(24,0,180,170,FALSE,FALSE,0,0)==0);
    logLine(L"Brace reaction, friction, recoil and self-recovery PASS\r\n");
    CHECK(teamDynamicsTests());
    CHECK(checkSlip(14,24,0,FALSE)==0);
    CHECK(checkSlip(20,24,0,TRUE)==0);
    CHECK(checkSlip(20,25,37,TRUE)==0);
    CHECK(checkSlip(20,30,-90,TRUE)==0);
    CHECK(checkWitness()==0);
    CHECK(checkTeam(24,0,TRUE)==0);
    CHECK(checkTeam(25,37,FALSE)==0);
    CHECK(checkTeam(30,-90,TRUE)==0);
    CHECK(checkTandem(24,0,0,4,TEAM_NORMAL)==0);
    CHECK(checkTandem(24,0,1,4,TEAM_NORMAL)==0);
    CHECK(checkTandem(25,37,2,3,TEAM_NORMAL)==0);
    CHECK(checkTandem(30,-90,3,4,TEAM_NORMAL)==0);
    CHECK(checkTandem(24,0,1,4,TEAM_CAUTIOUS)==0);
    logLine(L"Tandem traction, two-way grip, cautious invitation, floor set-down and next pickup PASS\r\n");
    CHECK(!checkProtection(24,0,1,FALSE,180,170));
    CHECK(!checkProtection(25,37,1,TRUE,180,170));
    CHECK(!checkProtection(30,-90,3,FALSE,180,170));
    CHECK(!checkProtection(24,0,2,FALSE,170,189));
    CHECK(!checkProtection(25,37,1,FALSE,205,150));
    logLine(L"Wet grip, recovery, impact, planted retreat, final pose and continuity PASS\r\n");
    CHECK(checkHaul()==0);
    if(argument(L"--haul"))return haulFilm(&s)?0:1;
    if(argument(L"--tandem")||argument(L"--tandem-preview"))return tandemFilm(&s,argument(L"--tandem-preview"))?0:1;
    if(argument(L"--protect")||argument(L"--protect-preview"))return tandemFilm(&s,argument(L"--protect-preview"))?0:1;
    if(argument(L"--contact")||argument(L"--contact-preview"))return contactFilm(&s,argument(L"--contact-preview"))?0:1;
    if(argument(L"--torque")||argument(L"--torque-preview"))return torqueFilm(&s,argument(L"--torque-preview"))?0:1;
    if(argument(L"--muscle")||argument(L"--muscle-preview"))return muscleFilm(&s,argument(L"--muscle-preview"))?0:1;
    if(argument(L"--fall"))return fallFilm(&s,FALSE)?0:1;
    if(argument(L"--recovery")||argument(L"--recovery-preview"))return recoveryFilm(&s,argument(L"--recovery-preview"))?0:1;
    if(argument(L"--balance")||argument(L"--balance-preview"))return balanceFilm(&s,argument(L"--balance-preview"))?0:1;
    if(argument(L"--slip"))return slipFilm(&s)?0:1;
    if(argument(L"--team")||argument(L"--team-preview"))return teamFilm(&s,argument(L"--team-preview"))?0:1;
    if(argument(L"--brace")||argument(L"--brace-preview"))return braceFilm(&s,argument(L"--brace-preview"))?0:1;
    if(argument(L"--skid")||argument(L"--skid-preview"))return skidFilm(&s,argument(L"--skid-preview"))?0:1;
    logLine(L"Load transfer, contact IK, finger hinges, tissue and fabric PASS\r\n");
    if(argument(L"--loads"))return loadMovies(&s);
    logLine(L"Planted feet, shoe clearance, leg lengths, chair transfer, holds and pivot PASS\r\n");
    if(argument(L"--locks"))return hairTake();
    if(argument(L"--movement"))return movementTake(L"Lin",FALSE)||movementTake(L"Zhou",FALSE);
    if(argument(L"--benchmark"))return benchmark();
    CHECK(!checkAnatomy());
    CHECK(!checkSilhouettes());
    CHECK(!checkCasting());
    if(argument(L"--cafe"))return checkCafe(TRUE);
    CHECK(!checkCafe(FALSE));
    CHECK(!auditionTest(&s));
    if(argument(L"--gallery")){
        CHECK(!checkDrama(FALSE));
        setup(&p,1);
        int frames[]={0,28,48,85,68,119};
        for(int i=0;i<COUNT(frames);i++){
            int k=frames[i];
            U64 start=ticks();
            render(&s,&p,k,k>=p.cut,1920,1080);
            wsprintfW(msg,L"Frame %d: %u ms, %d triangles\r\n",k,(U32)(ticks()-start),s.triangles);
            logLine(msg);
            wsprintfW(name,L"shot%d.bmp",i);
            CHECK(bitmap(name,1920,1080,s.pixels));
        }
        for(int i=0;i<2;i++){
            Object *a=&p.obj[i+1];
            Vec pos=a->base.position;
            Camera *c=&p.cam[0];
            c->mode=FREE;c->eye=add(pos,turn(vec(-.25f,1.25f,1.58f),a->base.angle));
            c->yaw=a->base.angle+191.31f;c->pitch=-2;c->fov=28;
            render(&s,&p,0,0,1280,720);
            CHECK(bitmap(i?L"portrait1.bmp":L"portrait0.bmp",1280,720,s.pixels));
        }
        return 0;
    }
    CHECK(!checkDrama(demo));
    CHECK(!verifyRaster());CHECK(!verifyFiles());CHECK(catalogTest());
    setup(&p,1);CHECK(validProject(&p));
    setup(&copy,0);CHECK(validProject(&copy));
    CHECK(insertObject(&copy,BOX,vec(0,0,0))==0);
    CHECK(insertObject(&copy,GROUND,vec(0,0,0))==1);
    CHECK(insertObject(&copy,COLUMN,vec(1,0,0))==2);
    render(&s,&copy,0,0,320,180);
    CHECK(s.triangles>100);
    CHECK(saveProject(L"Harbor.ehp",&p)&&loadProject(L"Harbor.ehp",&copy));
    CHECK(digest(&p,sizeof p)==digest(&copy,sizeof copy));
    CHECK(publish(L"Walker.eha",&p.obj[1],FALSE));
    CHECK(!publish(L"Walker.eha",&p.obj[1],FALSE));
    CHECK(importAsset(L"Walker.eha",&copy)&&copy.obj[3].id!=copy.obj[1].id);
    CHECK(publish(L"Fork.eha",&copy.obj[3],TRUE));
    CHECK(saveProject(L"Backup.ehp",&copy)&&saveProject(L"Backup.ehp",&p));
    CHECK(loadProject(L"Backup.ehp.bak",&copy)&&copy.count==4);
    removeObject(&copy,1);
    CHECK(cameraAt(&copy,100,1).missing);
    copy.obj[0].count=KEYS+1;
    CHECK(!saveProject(L"Bad.ehp",&copy));
    HANDLE bad=CreateFileW(L"Bad.ehp",GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
    CHECK(writeAll(bad,"BAD",3));CloseHandle(bad);
    CHECK(!loadProject(L"Bad.ehp",&p)&&validProject(&p));
    CHECK(atFrame(&p.obj[1],119).position.y==6);
    CHECK(cameraAt(&p,119,1).eye.y>cameraAt(&p,48,1).eye.y);
    U32 hashes[120];U64 t=ticks();
    U32 longest=0;
    for(int i=0;i<120;i++){
        U64 start=ticks();
        render(&s,&p,i,i>=p.cut,640,360);
        U32 duration=(U32)(ticks()-start);
        if(duration>longest)longest=duration;
        hashes[i]=digest(s.pixels,640*360*4);
        // The follow shot must keep the lead in view for the entire walk.
        if(i>=p.cut)CHECK(s.ids[180*640+320]==p.obj[1].id);
    }
    wsprintfW(msg,L"640x360: 120 frames %u ms, longest render %u ms, %u submitted triangles\r\n",(U32)(ticks()-t),longest,s.triangles);
    logLine(msg);CHECK(s.triangles>=50000);
    int frames[]={119,0,72,47,48,71};
    for(int i=0;i<COUNT(frames);i++){
        int k=frames[i];
        render(&s,&p,k,k>=p.cut,640,360);
        CHECK(hashes[k]==digest(s.pixels,640*360*4));
    }
    // Changing environment must invalidate the cached street and shadow layers.
    copy=p;
    int total=s.triangles;
    U32 depths=digest(s.depth,640*360*4);
    copy.night=0;
    render(&s,&copy,71,1,640,360);
    CHECK(depths==digest(s.depth,640*360*4)&&hashes[71]!=digest(s.pixels,640*360*4));
    copy.season=3;
    render(&s,&copy,71,1,640,360);
    CHECK(s.triangles<total);
    copy=p;copy.lightAngle=90;
    render(&s,&copy,71,1,640,360);
    CHECK(hashes[71]!=digest(s.pixels,640*360*4));
    copy=p;copy.obj[2].appearance=0;
    render(&s,&copy,71,1,640,360);
    CHECK(hashes[71]!=digest(s.pixels,640*360*4));
    render(&s,&p,71,1,640,360);
    CHECK(hashes[71]==digest(s.pixels,640*360*4));
    int w=demo?1920:320,h=demo?1080:180;
    t=ticks();
    CHECK(openMovie(&movie,L"Harbor.avi",&p,w,h));
    for(int i=0;i<120;i++){
        render(&s,&p,i,i>=p.cut,w,h);
        if(i==0||i==48||i==92){
            wsprintfW(name,L"frame-%04d.bmp",i);
            CHECK(bitmap(name,w,h,s.pixels));
        }
        CHECK(appendMovie(&movie,s.pixels));
        if(i==16){
            pauseMovie(&movie);
            copy=p;copy.fog=70;
            CHECK(!openMovie(&movie,L"Harbor.avi",&copy,w,h));
            CHECK(openMovie(&movie,L"Harbor.avi",&p,w,h)&&movie.next==17);
        }
    }
    CHECK(finishMovie(&movie));
    wsprintfW(msg,L"%dx%d: MJPEG 120 frames %u ms\r\n",w,h,(U32)(ticks()-t));logLine(msg);
    CHECK(checkMovie(L"Harbor.avi",w,h,24,120));
    CHECK(!checkMovie(L"Harbor.avi",w,h,30,120));
    // A torn record must roll back only the damaged suffix.
    p.frames=3;
    CHECK(openMovie(&movie,L"Torn.avi",&p,w,h));
    CHECK(appendMovie(&movie,s.pixels)&&appendMovie(&movie,s.pixels));
    LARGE_INTEGER shortEnd;shortEnd.QuadPart=(LONGLONG)movie.offset-5;
    CHECK(SetFilePointerEx(movie.file,shortEnd,NULL,FILE_BEGIN)&&SetEndOfFile(movie.file));
    pauseMovie(&movie);
    CHECK(openMovie(&movie,L"Torn.avi",&p,w,h)&&movie.next==1);
    CHECK(appendMovie(&movie,s.pixels)&&appendMovie(&movie,s.pixels)&&finishMovie(&movie));
    CHECK(checkMovie(L"Torn.avi",w,h,24,3));
    CHECK(openSegment(&movie,L"Section.avi",&p,w,h,1,2));
    CHECK(appendMovie(&movie,s.pixels));pauseMovie(&movie);
    CHECK(!openSegment(&movie,L"Section.avi",&p,w,h,0,2));
    CHECK(openSegment(&movie,L"Section.avi",&p,w,h,1,2)&&movie.next==1);
    CHECK(appendMovie(&movie,s.pixels)&&finishMovie(&movie));
    CHECK(checkMovie(L"Section.avi",w,h,24,2));
    CHECK(drawTest(L"Studio.bmp"));
    if(argument(L"--fit")||argument(L"--casting")){
        CHECK(dressSamples());
        logLine(L"Calibrated cast across all sample projects PASS\r\n");
    }
    logLine(L"PASS\r\n");return 0;
}
