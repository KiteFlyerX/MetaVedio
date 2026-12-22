#include "anatomy.h"
#include "drama.h"
#include "grip.h"
#include "soft.h"

enum { FRAMES=120, WIDTH=960, HEIGHT=540 };
static const WCHAR *const takes[]={L"Zhou-cup",L"Zhou-water",L"Zhou-crate"};
static const WCHAR *const commands[]={L"lift_cup",L"lift_bottle",L"lift_crate"};

static BOOL closeTo(Vec a,Vec b,float length){
    Vec d=sub(a,b);
    float error=root(dot(d,d))-length;
    return error>-.0001f&&error<.0001f;
}
// Compare against the joints sent to F2. In particular a wrist clamped
// to maximum reach must not quietly leave its prop behind.
static BOOL arms(const Project *p,int fps){
    static StudyPose pose;
    const Object *o=p->obj;
    Rig rig={0};
    rig.cs=1;rig.shape=&p->profiles[0].shape;
    Beat b=p->drama.beats[0];b.last=5*fps-1;
    rig.action=&b;
    Vec previous[2]={{0}};
    for(int f=0;f<=b.last;f++){
        capturePose(&rig,o,b.from,f,fps,&pose);
        const LoadPose *load=&pose.motion.load;
        for(int i=0;i<2;i++){
            int side=i?1:-1;
            if(!liftingHand(load,side))continue;
            ArmJoints a=pose.arm[i];
            a.shoulder.z/=pose.height;a.elbow.z/=pose.height;a.wrist.z/=pose.height;
            if(!closeTo(a.shoulder,a.elbow,.316f)||!closeTo(a.elbow,a.wrist,.271f))return FALSE;
            Vec step=sub(a.elbow,previous[i]);
            if(f&&dot(step,step)>.075f*.075f)return FALSE;
            previous[i]=a.elbow;
            if(load->reach==1&&!closeTo(a.wrist,loadWrist(load,side),0)){
                Vec d=sub(a.wrist,loadWrist(load,side));
                WCHAR msg[112];
                wsprintfW(msg,L"Missed grip at %d/%d side %d by %d microns\r\n",
                    f,fps,side,(int)(1000000*root(dot(d,d))));logLine(msg);return FALSE;
            }
        }
    }
    return TRUE;
}
static BOOL direct(Project *p,int which){
    static Observation seen;
    int action=LIFT_CUP+which;
    Decision d={0};
    d.action=action;
    if(!lifting(action))return FALSE;
    clearBeats(p);
    p->frames=p->night=p->fog=p->cut=48;p->fps=24;
    observeScene(p,0,0,&seen);
    seen.seated=1;
    if(planBeat(p,&seen,&d))return FALSE;
    seen.seated=0;d.target=1;
    if(planBeat(p,&seen,&d))return FALSE;
    d.target=0;
    if(!planBeat(p,&seen,&d)||p->frames!=FRAMES||p->cut!=FRAMES||
       p->night!=FRAMES||p->fog!=FRAMES||!validProject(p))return FALSE;
    return arms(p,24)&&arms(p,25)&&arms(p,30);
}
static BOOL sequence(Rehearsal *job,const WCHAR *request,WCHAR *response){
    if(!*request||job->completed>=COUNT(commands))return FALSE;
    wsprintfW(response,L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"%s\\\",\\\"target\\\":0,\\\"line\\\":\\\"\\\",\\\"memory\\\":\\\"\\\"}\"}}]}",commands[job->completed]);
    return TRUE;
}
BOOL loadTests(void){
    static Rehearsal job;
    Project *p=&job.project;
    setup(p,0);insertObject(p,ACTOR,vec(0,0,0));
    for(int i=0;i<COUNT(takes);i++){
        for(int j=0;j<3;j++){
            p->profiles[0].shape.build=80+20*j;
            p->profiles[0].shape.height=150+27*j;
            if(!direct(p,i))return FALSE;
        }
    }
    clearBeats(p);
    job.rounds=COUNT(takes);job.completed=0;
    lstrcpyW(job.provider.model,L"test");
    if(!rehearse(&job,sequence)||p->frames!=3*FRAMES||p->drama.count!=3)return FALSE;
    for(int i=0;i<COUNT(takes);i++){
        const Beat *b=p->drama.beats+i;
        if(b->action!=LIFT_CUP+i||b->first!=i*FRAMES||b->last!=(i+1)*FRAMES-1)return FALSE;
    }
    return TRUE;
}

static BOOL stage(Project *p){
    if(!loadProject(L"..\\Zhou-acting.ehp",p)||p->count!=1||
       p->obj[0].type!=ACTOR||!p->profiles[0].photo)return FALSE;
    clearBeats(p);
    Object *actor=p->obj;
    actor->base=(Pose){0};actor->count=actor->walk=0;
    p->lightAngle=-6;
    // A small neutral set with a skirting board. All pieces stay
    // editable and share the actor's ordinary shadow pass.
    static const struct { Vec at,size;U32 color; } room[]={
        {{0,0,-.10f},{20,12,.10f},0x94877c},
        {{0,-2.35f,-.12f},{14,.10f,5},0x748283},
        {{0,-2.284f,-.04f},{14,.06f,.122f},0x504940}
    };
    for(int i=0;i<COUNT(room);i++){
        int index=insertObject(p,BOX,turn(room[i].at,-45));
        if(index<0)return FALSE;
        p->obj[index].base.angle=-45;
        p->obj[index].size=room[i].size;p->obj[index].color=room[i].color;
    }
    for(int i=0;i<2;i++){
        Camera *c=p->cam+i;*c=(Camera){0};
        c->yaw=i?173.f:120.f;c->pitch=i?-16.f:-6.f;c->fov=i?23.f:34.f;
        Vec aim=i?vec(.055f,.34f,1.072f):vec(0,.23f,.90f);
        c->eye=add(aim,turn(i?vec(0,-1.95f,.559f):vec(0,-3.74f,.393f),c->yaw));
    }
    return TRUE;
}
// Four samples per output pixel keep the thin tendons, cuffs and metal
// rails from flickering. Resolve in place in the normal 1080p workspace.
void loadFilmFrame(Surface *s,const Project *p,int frame,int lens){
    if(lens==2){
        Inspection view={BONES_MASK|MUSCLE_MASK,-1,0,-52,0,1,TRUE};
        inspectBody(s,p,0,frame,view,2*WIDTH,2*HEIGHT);
    }else if(lens==3)renderUncorrected(s,p,frame,2*WIDTH,2*HEIGHT);
    else render(s,p,frame,lens,2*WIDTH,2*HEIGHT);
    for(int y=0;y<HEIGHT;y++)for(int x=0;x<WIDTH;x++){
        const U32 *q=s->pixels+4*y*WIDTH+2*x;
        U32 a=q[0],b=q[1],c=q[2*WIDTH],d=q[2*WIDTH+1];
        U32 rb=(a&0xff00ff)+(b&0xff00ff)+(c&0xff00ff)+(d&0xff00ff)+0x020002;
        U32 g=(a&0xff00)+(b&0xff00)+(c&0xff00)+(d&0xff00)+0x0200;
        s->pixels[y*WIDTH+x]=((rb>>2)&0xff00ff)|((g>>2)&0xff00);
    }
}
static BOOL film(Surface *s,Project *p,int which,int lens){
    static Movie movie;
    WCHAR project[48],clip[48];
    wsprintfW(project,L"%s.ehp",takes[which]);
    wsprintfW(clip,L"%s%s.avi",takes[which],lens==2?L"-structure":lens?L"-detail":L"");
    if(!lens){
        if(!direct(p,which))return FALSE;
        wsprintfW(p->drama.direction,L"林舟原地试镜，%s，稳住后放回桌面。",actionLabel(LIFT_CUP+which));
        if(!saveProject(project,p))return FALSE;
    }
    if(!openMovie(&movie,clip,p,WIDTH,HEIGHT))return FALSE;
    U32 hash[FRAMES];
    for(int f=0;f<FRAMES;f++){
        loadFilmFrame(s,p,f,lens);
        hash[f]=digest(s->pixels,WIDTH*HEIGHT*sizeof(U32));
        if(!appendMovie(&movie,s->pixels)){pauseMovie(&movie);return FALSE;}
    }
    if(!finishMovie(&movie)||!checkMovie(clip,WIDTH,HEIGHT,p->fps,FRAMES))return FALSE;
    clearTextureCache();
    if(!loadProject(project,p)||p->drama.count!=1||p->drama.beats[0].action!=LIFT_CUP+which)return FALSE;
    static const int order[]={119,64,40,90,30,0,52};
    for(int j=0;j<COUNT(order);j++){
        int f=order[j];loadFilmFrame(s,p,f,lens);
        if(hash[f]!=digest(s->pixels,WIDTH*HEIGHT*sizeof(U32)))return FALSE;
    }
    return hash[0]!=hash[64]&&hash[40]!=hash[64];
}
int loadMovies(Surface *s){
    static Project p;
    if(!stage(&p)){logLine(L"Load takes require ..\\Zhou-acting.ehp\r\n");return 1;}
    U64 start=ticks();
    for(int i=0;i<COUNT(takes);i++){
        logLine(takes[i]);
        for(int lens=0;lens<3;lens++){
            if(!film(s,&p,i,lens)){logLine(L" render or reverse seek FAILED\r\n");return 1;}
        }
        logLine(L" 3 x 120 frames, EHP, AVI, detail camera and F2 seek PASS\r\n");
    }
    WCHAR report[100];
    wsprintfW(report,L"1080 frames with encoding, project I/O and replay checks: %u ms\r\n",(U32)(ticks()-start));
    logLine(report);
    return 0;
}
