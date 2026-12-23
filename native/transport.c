#include "skid.h"
#include "cargo.h"
#include "grip.h"
#include "drama.h"
#include "slip.h"
#include "team.h"
#include "brace.h"
#include "study.h"
#include "solid.h"

enum { WIDTH=960, HEIGHT=540, BOX_INDEX=3 };
enum { PILLAR, DROP, CATCH_BOX, DRY };

static BOOL castLin(Project *p){
    static Project peer;
    const WCHAR *actor=L"..\\Lin-acting.ehp";
    int i=insertObject(p,ACTOR,vec(2,-1,0));
    if(i<0)return FALSE;
    if(GetFileAttributesW(actor)==INVALID_FILE_ATTRIBUTES&&GetLastError()==ERROR_FILE_NOT_FOUND){
        p->obj[i].appearance=1;p->obj[i].color=0x486d70;
    }else{
        if(!loadProject(actor,&peer)||peer.count!=1||peer.obj[0].type!=ACTOR||!peer.profiles[0].photo)return FALSE;
        copyLook(p,i,&peer,0);
    }
    lstrcpyW(p->drama.roles[i].name,L"林夏");p->obj[i].base.angle=65;
    lstrcpyW(p->drama.roles[i].goal,L"留意搬运中的林舟，发现危险时决定如何回应。");
    return TRUE;
}
static BOOL witness(Project *p,int mode){
    int i=p->count;
    if(!castLin(p))return FALSE;
    lstrcpyW(p->drama.direction,L"林舟把木箱搬到空台，林夏在旁边观察。");
    p->obj[BOX_INDEX].appearance=mode!=DRY;
    if(!planHaul(p,0,0,0,0,NULL))return FALSE;
    const Route *r=p->routes;
    if((mode==DROP)!=dropped(r)||(mode==CATCH_BOX)!=(r->cushion==1))return FALSE;
    p->cam[0]=(Camera){.eye={.24f,4.92f,1.81f},.yaw=180,.pitch=-10,.fov=29};
    Camera *c=&p->cam[1];
    *c=(Camera){.eye={-1,2.67f,1.31f},.yaw=180,.pitch=-7,.fov=30};
    if(mode==DROP){
        if(!respondToDrop(p,i)||p->drama.beats[1].action!=APPROACH)return FALSE;
        int off=(int)((testStart(r)+r->cushion-1)*p->fps+.5f);
        // Track the grip, tilt down during free fall, then include the witness.
        const Key keys[]={
            {0,0,{{-1,2.67f,1.31f},180,-9}},
            {60,0,{{-1,2.67f,1.31f},180,-5}},
            {off-17,0,{{0,2.67f,1.31f},180,-5}},
            {off,0,{{0,2.67f,1.31f},180,-7}},
            {off+10,0,{{0,2.67f,1.31f},180,-23}},
            {off+25,0,{{0,2.67f,1.31f},180,-23}},
            {off+60,0,{{.53f,3.61f,1.55f},180,-9}}
        };
        for(int j=0;j<COUNT(keys);j++)if(setKey(c->keys,&c->count,keys[j].frame,keys[j].pose,0)<0)return FALSE;
    }
    return validProject(p);
}
static BOOL castZhou(Project *p){
    const WCHAR *actor=L"..\\Zhou-acting.ehp";
    if(GetFileAttributesW(actor)==INVALID_FILE_ATTRIBUTES&&GetLastError()==ERROR_FILE_NOT_FOUND){
        // The source tree contains no private portrait or model weights.
        // Keep the same stage and a repeatable procedural performer.
        setup(p,0);insertObject(p,ACTOR,vec(0,0,0));
        p->obj[0].appearance=0;
        lstrcpyW(p->drama.roles[0].name,L"林舟");
        logLine(L"Zhou-acting.ehp absent, using procedural actor without photo\r\n");
    }else if(!loadProject(actor,p)||p->count!=1||
             p->obj[0].type!=ACTOR||!p->profiles[0].photo)return FALSE;
    clearBeats(p);
    p->frames=p->cut=p->night=p->fog=1;p->fps=24;
    p->obj[0].base=(Pose){vec(-1,0,0),0,0};
    p->obj[0].count=p->obj[0].walk=0;
    return TRUE;
}
static BOOL stage(Project *p,int mass,int mode){
    if(!castZhou(p))return FALSE;
    if(!addCarrySet(p,0,0)||p->obj[BOX_INDEX].type!=CARGO)return FALSE;
    p->obj[BOX_INDEX].base.pose=(float)mass;
    // The same editable pillar obstructs the crate in both takes. Keep
    // both benches in the frame, including the empty destination.
    static const struct { int type;Vec at,size;U32 color; } room[]={
        {COLUMN,{0,.28f,0},{.32f,.32f,1.18f},0xb85a35},
        {BOX,{0,0,-.10f},{16,12,.10f},0x968b7e},
        {BOX,{0,-2.4f,0},{14,.10f,5},0x728486},
        {BOX,{0,-2.32f,0},{14,.065f,.115f},0x414f51}
    };
    for(int i=mode==PILLAR?0:1;i<COUNT(room);i++){
        int n=insertObject(p,room[i].type,room[i].at);
        if(n<0)return FALSE;
        p->obj[n].size=room[i].size;p->obj[n].color=room[i].color;
    }
    p->lightAngle=9;
    if(mode!=PILLAR)return witness(p,mode);
    p->cam[0]=(Camera){.eye={0,4.7f,1.88f},.yaw=180,.pitch=-12,.fov=30};
    p->cam[1]=(Camera){.eye={0,.72f,6.4f},.yaw=180,.pitch=-84,.fov=25};
    wsprintfW(p->drama.direction,L"林舟尝试将 %d 千克的箱子绕过立柱搬到另一张工作台，抬不动就松手。",mass);
    if(!planHaul(p,0,0,0,0,NULL)||!validProject(p))return FALSE;
    const Beat *b=p->drama.beats;
    return p->drama.count==1&&b->action==HAUL&&b->target==p->obj[BOX_INDEX].id&&
        b->first==0&&b->last==p->frames-1&&p->cut==p->frames&&p->night==p->frames&&
        p->fog==p->frames&&(mass==14?p->routes[0].count>0:p->routes[0].count==0);
}

static int rounded(float value){return (int)(value+(value<0?-.5f:.5f));}

// Measure the rendered prop in world space. Travel is displacement from
// the first table (including motion towards the body), not route length.
static BOOL samples(HANDLE file,const Project *p,int mass){
    static const char header[]="frame,mass,force,height,travel,grip\r\n";
    if(!writeAll(file,header,sizeof header-1))return FALSE;
    const Object *box=p->obj+BOX_INDEX;
    int peak=0,raised=0;
    for(int f=0;f<p->frames;f++){
        LoadPose load=actionLoad(p->drama.beats,p->routes,f,p->fps);
        Vec d=sub(stagePose(p,box,f,NULL).position,box->base.position);
        // Include the horizontal reaction when the carrier turns or stops.
        int force=rounded(root(dot(load.reaction,load.reaction))),grip=rounded(100*load.grip);
        int height=rounded(1000*d.z),travel=rounded(1000*root(d.x*d.x+d.y*d.y));
        if(load.mass!=mass||grip<0||grip>100||(mass==34&&(height||travel)))return FALSE;
        if(f==p->frames-1&&(height||travel!=(mass==14?2000:0)))return FALSE;
        peak=maxI(peak,force);raised=maxI(raised,height);
        WCHAR wide[96];char line[96];
        int n=wsprintfW(wide,L"%d,%d,%d,%d,%d,%d\r\n",f,mass,force,height,travel,grip);
        for(int j=0;j<n;j++)line[j]=(char)wide[j];
        if(!writeAll(file,line,(U32)n))return FALSE;
    }
    return peak>0&&(mass==34||raised>0);
}

static BOOL readings(const Project *p,int mass){
    const WCHAR *path=mass==14?L"Haul.csv":L"Overload.csv";
    WCHAR temp[48];
    wsprintfW(temp,L"%s.%08X.tmp",path,GetCurrentProcessId());
    HANDLE file=CreateFileW(temp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return FALSE;
    if(samples(file,p,mass))return finishFile(file,temp,path,TRUE);
    CloseHandle(file);DeleteFileW(temp);return FALSE;
}

static void takeFrame(Surface *s,const Project *p,int frame,int lens){
    if(lens==2){
        Inspection view={BONES_MASK|(MUSCLE_MASK&~PART_BIT(FACE_MUSCLE)),-1,0,18,9,.91f,TRUE};
        if(p->drama.count&&p->drama.beats[0].action==TUMBLE){view.yaw=-77;view.pitch=17;view.zoom=.95f;}
        inspectBody(s,p,0,frame,view,WIDTH,HEIGHT);
    }else loadFilmFrame(s,p,frame,lens);
}
static BOOL film(Surface *s,Project *p,const WCHAR *project,const WCHAR *path,int lens){
    static Movie movie;
    if(!openMovie(&movie,path,p,WIDTH,HEIGHT))return FALSE;
    int last=p->frames-1;
    // A crossing can be keyed entirely by the director, with no AI beats.
    int beats=p->drama.count,action=beats?p->drama.beats[beats-1].action:0;
    int probe[]={last,last/2,last/4,3*last/4,0};
    U32 hashes[COUNT(probe)]={0};
    for(int f=0;f<=last;f++){
        // Also sample the probe frames of a resumed prefix, without
        // appending any frame already verified by the movie journal.
        int slot=-1;
        for(int j=0;j<COUNT(probe);j++)if(f==probe[j])slot=j;
        if(f<movie.next&&slot<0)continue;
        takeFrame(s,p,f,lens);
        if(slot>=0)hashes[slot]=digest(s->pixels,WIDTH*HEIGHT*sizeof(U32));
        if(f>=movie.next&&!appendMovie(&movie,s->pixels)){pauseMovie(&movie);return FALSE;}
    }
    if(!finishMovie(&movie)){pauseMovie(&movie);return FALSE;}
    if(!checkMovie(path,WIDTH,HEIGHT,p->fps,p->frames))return FALSE;
    clearTextureCache();
    if(!loadProject(project,p)||!validProject(p)||p->frames!=last+1||
       p->drama.count!=beats||(beats&&p->drama.beats[beats-1].action!=action))return FALSE;
    for(int j=0;j<COUNT(probe);j++){
        takeFrame(s,p,probe[j],lens);
        if(hashes[j]!=digest(s->pixels,WIDTH*HEIGHT*sizeof(U32)))return FALSE;
    }
    return hashes[1]!=hashes[4];
}

BOOL haulFilm(Surface *s){
    static Project p;
    for(int i=0;i<2;i++){
        int mass=i?34:14;
        const WCHAR *project=i?L"Zhou-overload.ehp":L"Zhou-haul.ehp";
        if(!stage(&p,mass,PILLAR)){logLine(L"Haul staging FAILED\r\n");return FALSE;}
        if(!saveProject(project,&p)||!readings(&p,mass)){logLine(L"Haul EHP or CSV FAILED\r\n");return FALSE;}
        if(!film(s,&p,project,i?L"Zhou-overload.avi":L"Zhou-haul.avi",0))return FALSE;
        if(!i&&!film(s,&p,project,L"Zhou-haul-overhead.avi",1))return FALSE;
        WCHAR msg[112];
        wsprintfW(msg,L"%s %d frames x %d, CSV, movie index and reverse seek PASS\r\n",project,p.frames,i?1:2);
        logLine(msg);
    }
    return TRUE;
}

static BOOL slipReadings(const Project *p,const WCHAR *file){
    WCHAR part[64];wsprintfW(part,L"%s.part",file);
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    static const char header[]="frame,mass,force,gap,tilt,grip,state\r\n";
    BOOL ok=writeAll(h,header,sizeof header-1);
    const Beat *b=p->drama.beats;
    const Route *r=p->routes;
    BOOL slipped=FALSE;
    for(int f=0;ok&&f<p->frames;f++){
        LoadPose load=actionLoad(b,r,f,p->fps);
        float phase=clamp((float)f/b->last,0,1);
        float angle=crateTilt(p,b->target,f);
        float gap=placedCargo(p,p->obj+BOX_INDEX,f).position.z-.231f*root(sine(angle)*sine(angle));
        float off=looseAge(r,phase);
        if(load.slip>.005f)slipped=TRUE;
        int state=load.force?1:0;
        if(load.lift>.01f)state=2;
        if(slipped&&load.slip>0)state=3;
        else if(slipped&&load.lift>.01f)state=4;
        if(off>=0){
            BodyState physical=tumble(r,off);
            gap=bottomGap(r,&physical);
            state=physical.sleeping?7:physical.contactMade?6:5;
            if(f>b->last)state=8;
        }else if(phase>.8f&&load.lift<.01f)state=9;
        if(gap<-.0001f){ok=FALSE;break;}
        WCHAR wide[96];char row[96];
        int n=wsprintfW(wide,L"%d,%d,%d,%d,%d,%d,%d\r\n",f,(int)r->carry.mass,
            rounded(root(dot(load.reaction,load.reaction))),rounded(gap*1000),
            rounded(angle*10/DEG),rounded(100*load.grip*(1-.68f*load.slip)),state);
        for(int j=0;j<n;j++)row[j]=(char)wide[j];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,file,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
BOOL slipFilm(Surface *s){
    static Project project;
    static const WCHAR *const names[]={L"",L"Zhou-drop",L"Zhou-catch",L"Zhou-dry"};
    for(int i=DROP;i<=DRY;i++){
        WCHAR file[48],clip[48],data[48],msg[144];
        wsprintfW(file,L"%s.ehp",names[i]);wsprintfW(clip,L"%s.avi",names[i]);
        wsprintfW(data,L"%s.csv",names[i]);
        if(!stage(&project,i==CATCH_BOX?14:20,i)){logLine(L"Grip scene failed\r\n");return FALSE;}
        if(!saveProject(file,&project)||!slipReadings(&project,data)){logLine(L"Grip data failed\r\n");return FALSE;}
        if(!film(s,&project,file,clip,0))return FALSE;
        if(i==DROP&&!film(s,&project,file,L"Zhou-drop-detail.avi",1))return FALSE;
        wsprintfW(msg,L"%s %d frames x %d, reloaded film and sampled pixels PASS\r\n",
            file,project.frames,i==DROP?2:1);logLine(msg);
    }
    return TRUE;
}

static void panel(Project *p,Vec base,Vec size,U32 color){
    int i=insertObject(p,BOX,base);
    p->obj[i].size=size;p->obj[i].color=color;
}
// Side walls close the former frontal set when the camera crosses to
// the right. Keep every shelf and mullion editable in the scene.
static void workshop(Project *p){
    U32 trim=0x4c5b5c,base=0x536e70,wall=0xb6b3a6;
    panel(p,vec(0,4.8f,0),vec(14,.16f,5),wall);
    panel(p,vec(0,4.69f,0),vec(14,.10f,1.08f),base);
    panel(p,vec(0,4.61f,1.08f),vec(14,.08f,.052f),trim);
    panel(p,vec(0,4.6f,0),vec(14,.10f,.10f),0x354444);
    panel(p,vec(-4.4f,1,0),vec(.18f,9,5),wall);
    panel(p,vec(-4.26f,1,0),vec(.10f,9,1.08f),base);
    panel(p,vec(-4.18f,1,1.08f),vec(.07f,9,.052f),trim);
    panel(p,vec(-4.17f,1,0),vec(.12f,9,.10f),0x354444);
    for(int j=0;j<3;j++){
        float x=-2.83f+3.04f*j;
        panel(p,vec(x,4.66f,1.32f),vec(2.38f,.1f,1.82f),0xb8d5d7);
        for(int k=-1;k<=1;k++)
            panel(p,vec(x+1.17f*k,4.56f,1.32f),vec(.065f,.09f,1.84f),trim);
        for(int k=0;k<3;k++)
            panel(p,vec(x,4.56f,1.32f+.90f*k),vec(2.4f,.09f,.056f),trim);
        panel(p,vec(x,4.51f,1.26f),vec(2.56f,.34f,.075f),0x85877e);
    }
    for(int j=0;j<3;j++){
        float y=-.7f+2.24f*j;
        panel(p,vec(-3.93f,y,0),vec(.49f,.066f,2.03f),trim);
        for(int k=0;k<4;k++)panel(p,vec(-3.95f,y-.38f*k,0),vec(.48f,.06f,.071f),0x3a4849);
    }
    for(int j=0;j<4;j++)
        panel(p,vec(-3.93f,1.53f,.17f+.57f*j),vec(.56f,4.55f,.059f),0x855a42);
    for(int j=0;j<3;j++)for(int k=0;k<5;k++){
        float y=-.39f+.9f*k;
        if((k+2*j)%5==0)continue;
        panel(p,vec(-3.92f,y,.229f+.57f*j),vec(.42f,.54f,.25f+.08f*((j+k)%3)),
            (j+k)%3?0xad845c:0x77868a);
        panel(p,vec(-3.704f,y,.347f+.57f*j),vec(.05f,.16f,.074f),0xe3d8b6);
    }
}
static BOOL pairScene(Project *p,BOOL challenge){
    static Project previous;
    if(!stage(&previous,20,DROP)||!continueShot(&previous,p))return FALSE;
    workshop(p);
    p->lightAngle=-38;
    p->frames=p->cut=p->night=p->fog=1;
    WCHAR error[224]={0};
    if(!planTeam(p,0,0,0,0,challenge,error)){
        logLine(error);logLine(L"\r\n");return FALSE;
    }
    lstrcpyW(p->drama.direction,L"刚才林舟失手，林夏走来帮忙。两人绕到箱子两侧，一起抬到工作台。");
    const Beat *b=p->drama.beats+2;
    const TeamLift *t=&p->routes[2].team;
    Camera *a=p->cam,*c=a+1;
    *a=(Camera){.eye={1.08f,-2.17f,2.23f},.yaw=14,.pitch=-29,.fov=40};
    *c=(Camera){.eye={2.2f,-.65f,1.55f},.yaw=66,.pitch=-26,.fov=26};
    int start=b->first,stop=b->last;
    // Open wide enough to see the walk around the table. Follow the
    // shared grasp in B using the same editable camera keys as the UI.
    const Key wide[]={
        {0,0,{a->eye,a->yaw,a->pitch}},
        {start/2,0,{{2.66f,-2.13f,2.18f},40,-22}},
        {start+8,0,{add(t->start,vec(2.63f,-2.18f,1.64f)),50,-13}},
        {start+36,0,{add(t->start,vec(2.63f,-2.18f,1.64f)),50,-18}},
        {start+79,0,{add(t->start,vec(2.63f,-2.18f,1.64f)),50,-12}},
        {start+95,0,{add(t->start,vec(2.63f,-2.18f,1.64f)),50,-12}},
        {stop-68,0,{add(t->end,vec(2.63f,-2.18f,1.64f)),50,-12}}
    };
    const Key rail[]={
        {0,0,{c->eye,c->yaw,c->pitch}},
        {start-13,0,{c->eye,c->yaw,c->pitch}},
        {start+21,0,{add(t->start,vec(1.56f,-.84f,.58f)),62,-11}},
        {start+44,0,{add(t->start,vec(1.56f,-.84f,.58f)),62,-11}},
        {start+75,0,{add(t->start,vec(1.56f,-.84f,1.42f)),62,-9}},
        {start+95,0,{add(t->start,vec(1.56f,-.84f,1.42f)),62,-9}},
        {stop-68,0,{add(t->end,vec(1.56f,-.84f,1.42f)),62,-9}},
        {stop-42,0,{add(t->end,vec(1.56f,-.84f,1.33f)),62,-10}}
    };
    for(int k=0;k<COUNT(wide);k++)if(setKey(a->keys,&a->count,wide[k].frame,wide[k].pose,0)<0)return FALSE;
    for(int k=0;k<COUNT(rail);k++)if(setKey(c->keys,&c->count,rail[k].frame,rail[k].pose,0)<0)return FALSE;
    return validProject(p);
}
static BOOL teamReadings(const Project *p,const WCHAR *path){
    WCHAR part[64];wsprintfW(part,L"%s.part",path);
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    static const char header[]="frame,mass,lead,partner,bottom,pitch,support,state\r\n";
    BOOL ok=writeAll(h,header,sizeof header-1);
    const Beat *b=p->drama.beats+2;
    const TeamLift *t=&p->routes[2].team;
    for(int f=0;ok&&f<p->frames;f++){
        float u=beatPhase(b,f),time=u*t->seconds,left=t->seconds-time;
        TeamState q=teamSample(t,u);
        int state=f<b->first?0:time<1.22f?1:q.bottom<.001f?2:time<3.2f?3:
            left<=1.23f?9:q.support>0?8:left<2.85f?7:teamProgress(t,u)>0?6:
            t->strategy==TEAM_YIELD&&time>3.33f&&time<3.48f?5:4;
        WCHAR wide[112];char row[112];
        int n=wsprintfW(wide,L"%d,%d,%d,%d,%d,%d,%d,%d\r\n",f,rounded(t->mass),rounded(q.force[0]),
            rounded(q.force[1]),rounded(q.bottom*1000),rounded(q.angle*10/DEG),rounded(q.support),state);
        for(int i=0;i<n;i++)row[i]=(char)wide[i];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,path,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
static BOOL takeStills(Surface *s,const Project *p,const WCHAR *name,const int *shots,int count,int lenses){
    static U8 jpeg[WIDTH*HEIGHT*4];
    for(int i=0;i<count;i++)for(int lens=0;lens<lenses;lens++){
        takeFrame(s,p,shots[i],lens);
        int n=jpegEncode(s->pixels,WIDTH,HEIGHT,jpeg,sizeof jpeg);
        if(n<=0)return FALSE;
        WCHAR path[40];wsprintfW(path,L"%s-%d-%d.jpg",name,i,lens);
        HANDLE h=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        if(h==INVALID_HANDLE_VALUE)return FALSE;
        BOOL ok=writeAll(h,jpeg,(U32)n);CloseHandle(h);
        if(!ok)return FALSE;
    }
    return TRUE;
}
static BOOL pairedStills(Surface *s,const Project *p,const WCHAR *name,const int *shots,int count){
    return takeStills(s,p,name,shots,count,2);
}
// Displacements and capsule overlaps in integer millimetres. The two
// views and the uncorrected control share the same source animation.
static BOOL contactReadings(const Project *p,const WCHAR *path){
    WCHAR part[64];wsprintfW(part,L"%s.part",path);
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    const char header[]="frame,shift0,shift1,pairBefore,pairAfter,selfBefore,selfAfter\r\n";
    BOOL ok=writeAll(h,header,sizeof header-1);
    for(int f=0;ok&&f<p->frames;f++){
        ContactFrame *result=solveContacts(p,f);
        const ContactReport *r=&result->report;
        Vec a=result->actor[0].shift,b=result->actor[1].shift;
        WCHAR line[128];char row[128];
        int n=wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d\r\n",f,rounded(1000*root(a.x*a.x+a.y*a.y)),
            rounded(1000*root(b.x*b.x+b.y*b.y)),rounded(1000*r->pairBefore),rounded(1000*r->pairAfter),
            rounded(1000*r->selfBefore),rounded(1000*r->selfAfter));
        release(result);
        for(int j=0;j<n;j++)row[j]=(char)line[j];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,path,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
BOOL contactFilm(Surface *s,BOOL stills){
    static Project p;
    for(int wide=0;wide<2;wide++){
        if(!castZhou(&p)||!castLin(&p))return FALSE;
        p.frames=p.cut=p.fog=p.night=73;
        for(int i=0;i<2;i++){
            Object *o=p.obj+i;
            float side=i?1.f:-1.f;
            o->base=(Pose){vec(side*(wide?.385f:.23f),side*1.12f,0),180.f*i};
            o->walk=1;o->count=0;
            Pose end=o->base;end.position.y*=-1;
            if(setKey(o->keys,&o->count,0,o->base,0)<0||setKey(o->keys,&o->count,72,end,0)<0)return FALSE;
        }
        panel(&p,vec(0,0,-.10f),vec(16,12,.10f),0x968b7e);
        panel(&p,vec(0,-4.9f,0),vec(14,.10f,5),0x728486);
        workshop(&p);p.lightAngle=-38;
        p.cam[0]=(Camera){.eye={2.29f,-3.54f,1.41f},.yaw=33,.pitch=-7,.fov=35};
        p.cam[1]=(Camera){.eye={.13f,-2.09f,1.42f},.yaw=4,.pitch=-6,.fov=35};
        lstrcpyW(p.drama.direction,L"林舟和林夏在工坊迎面走过，留意彼此的肩膀和摆臂。");
        const WCHAR *project=wide?L"Contact-wide.ehp":L"Contact-pass.ehp";
        if(!validProject(&p)||!saveProject(project,&p)||
           !contactReadings(&p,wide?L"Contact-wide.csv":L"Contact-pass.csv"))return FALSE;
        if(stills){
            int shots[]={0,24,32,34,36,38,42,48,72};
            if(!pairedStills(s,&p,wide?L"Contact-wide":L"Contact-pass",shots,COUNT(shots)))return FALSE;
        }else{
            if(!film(s,&p,project,wide?L"Contact-wide.avi":L"Contact-pass.avi",0))return FALSE;
            if(!wide&&(!film(s,&p,project,L"Contact-raw.avi",3)||!film(s,&p,project,L"Contact-detail.avi",1)))return FALSE;
        }
    }
    logLine(L"Passing actors, contact telemetry and clearance comparison PASS\r\n");
    return TRUE;
}
BOOL teamFilm(Surface *s,BOOL stills){
    static Project p;
    for(int k=1;k>=0;k--){
        if(!pairScene(&p,k))return FALSE;
        const WCHAR *file=k?L"Team-recover.ehp":L"Team-steady.ehp";
        WCHAR msg[128];
        wsprintfW(msg,L"Team: %d frames, pickup starts at %d, bench %d\r\n",p.frames,p.drama.beats[2].first,p.routes[2].team.bench);
        logLine(msg);
        if(!saveProject(file,&p)||!teamReadings(&p,k?L"Team-recover.csv":L"Team-steady.csv"))return FALSE;
        if(stills){
            int start=p.drama.beats[2].first;
            int shots[]={0,start/2,start+14,start+34,start+55,start+82,start+108,p.frames-45};
            return pairedStills(s,&p,L"Team",shots,COUNT(shots));
        }
        if(!film(s,&p,file,k?L"Team-recover.avi":L"Team-steady.avi",0))return FALSE;
        if(k&&!film(s,&p,file,L"Team-detail.avi",1))return FALSE;
        logLine(L"Team EHP, force traces, movie index and reverse seeks PASS\r\n");
    }
    return TRUE;
}


static BOOL skidReadings(const Project *p,const WCHAR *path){
    WCHAR part[64];wsprintfW(part,L"%s.part",path);
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    static const char header[]="frame,shoe,travel,normal,gripL,gripR,bottom,bench,state\r\n";
    BOOL ok=writeAll(h,header,sizeof header-1);
    const Beat *b=p->drama.beats;
    const Route *r=p->routes;
    for(int f=0;ok&&f<p->frames;f++){
        float phase=beatPhase(b,f),t=skidTime(r,phase);
        Skid q=skidAt(r,t);
        LoadPose a=haulLoad(b,r,phase);
        float height=q.release?flightGap(&q.box):a.prop.z;
        int state=t<0?(phase*r->carry.seconds<2.5f?0:1):q.benchForce?6:
            q.release?(q.box.rest?7:q.box.hit?5:4):q.arm.normal?3:
            t<1.66f?2:t<4?8:(1-phase)*r->carry.seconds<2.5f?10:9;
        WCHAR wide[144];char row[144];
        int n=wsprintfW(wide,L"%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",f,rounded(q.shoe*1000),
            rounded(q.arm.travel*1000),rounded(q.arm.normal),rounded(.5f*a.force-a.gripBias),
            rounded(.5f*a.force+a.gripBias),rounded(height*1000),rounded(q.benchForce),state);
        for(int j=0;j<n;j++)row[j]=(char)wide[j];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,path,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
static __declspec(noinline) BOOL tandemReadings(const Project *p,const WCHAR *path){
    WCHAR part[64];wsprintfW(part,L"%s.part",path);
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    const char header[]="frame,mass,zhou,lin,base,roll,slide0,slide1,pull0,pull1,state\r\n";
    BOOL ok=writeAll(h,header,sizeof header-1);
    const Beat *b=p->drama.beats+2;
    const TeamLift *t=&p->routes[2].team;
    for(int f=0;ok&&f<p->frames;f++){
        float phase=beatPhase(b,f),time=phase*t->seconds;
        TeamState q=teamSample(t,phase);
        Carrier *c=q.motion.carrier;
        int state=time<1.6f?0:time<TEAM_START?1:2;
        if(t->crossing.stride&&time>=t->crossing.onset){
            float age=time-t->crossing.onset;
            state=q.motion.lower?5:age<.28f?3:age<REBALANCE?4:2;
        }
        if(time>TEAM_START&&q.support>0)state=t->crossing.lower?6:7;
        WCHAR wide[150];char row[150];
        int n=wsprintfW(wide,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",f,rounded(t->mass),
            rounded(q.force[0]),rounded(q.force[1]),rounded(1000*q.bottom),rounded(q.angle*10/DEG),
            rounded(1000*c[0].slide),rounded(1000*c[1].slide),rounded(c[0].pull),rounded(c[1].pull),state);
        for(int j=0;j<n;j++)row[j]=(char)wide[j];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,path,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
// Contact readings for the two camera angles are evaluated on the same
// trajectory as the actor rig. A planted hand need not be bearing weight.
static __declspec(noinline) BOOL protectionReadings(const Project *p,const WCHAR *path){
    WCHAR part[64];wsprintfW(part,L"%s.part",path);
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    const char header[]="frame,knee0,palm0,knee1,palm1,assist,base,state\r\n";
    BOOL ok=writeAll(h,header,sizeof header-1);
    const Beat *b=p->drama.beats+2;
    const Route *r=p->routes+2;
    const TeamLift *t=&r->team;
    for(int f=0;ok&&f<p->frames;f++){
        float phase=beatPhase(b,f),time=phase*t->seconds;
        TeamState q=teamSample(t,phase);
        Protection a=teamLoad(b,r,0,phase).protect,c=teamLoad(b,r,1,phase).protect;
        int state=time<t->crossing.onset?0:!q.motion.lower?1:q.support==0?2:3;
        if(q.motion.settled){
            float age=time-q.motion.settled;
            state=t->seconds-time<.14f?8:age>1.6f&&!a.kneeForce&&!c.kneeForce?7:
                a.shared?6:a.kneeForce||c.kneeForce?5:4;
        }
        WCHAR wide[128];char row[128];
        int n=wsprintfW(wide,L"%d,%d,%d,%d,%d,%d,%d,%d\r\n",f,rounded(a.kneeForce),
            rounded(a.palmForce),rounded(c.kneeForce),rounded(c.palmForce),
            rounded(a.shared>0?a.shared:c.shared),rounded(q.bottom*1000),state);
        for(int j=0;j<n;j++)row[j]=(char)wide[j];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,path,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
BOOL tandemFilm(Surface *s,BOOL stills){
    static Project p;
    static const WCHAR *ordinary[]={L"Tandem-dry",L"Tandem-catch",L"Tandem-lower",L"Tandem-careful"};
    static const WCHAR *guarded[]={L"Protect-reach",L"Protect-solo",L"Protect-both"};
    BOOL guard=argument(L"--protect")||argument(L"--protect-preview");
    const WCHAR **names=guard?guarded:ordinary;
    for(int k=0;k<(guard?COUNT(guarded):COUNT(ordinary));k++){
        int patches=guard?2:k==3?1:k;
        int strategy=guard&&k==1?TEAM_INDEPENDENT:k==3?TEAM_CAUTIOUS:TEAM_NORMAL;
        if(!castZhou(&p)||!castLin(&p))return FALSE;
        p.obj[0].base=(Pose){vec(1,-TEAM_STAND,0),0};
        p.obj[1].base=(Pose){vec(1,TEAM_STAND,0),180};
        int box=insertObject(&p,CARGO,vec(1,0,0));
        p.obj[box].base.pose=24;
        insertObject(&p,WORKBENCH,vec(-1.2f,0,0));
        for(int i=0;i<2;i++){
            BOOL extended=guard&&(!i||k==2);
            int a=insertObject(&p,GROUND,vec(extended?-.11f:0,i?.62f:-.71f,-.001f));
            p.obj[a].size=vec(extended?.50f:.28f,.53f,1);
            p.obj[a].color=0x968b7e;p.obj[a].appearance=i<patches;
        }
        panel(&p,vec(0,0,-.10f),vec(guard?18.f:16.f,12,.10f),0x968b7e);
        panel(&p,vec(0,-3.6f,0),vec(guard?18.f:14.f,.10f,5),0x728486);
        int wall=p.count;
        workshop(&p);p.lightAngle=-38;
        if(guard){
            if(p.count>OBJECTS-10)return FALSE;
            for(int j=0;j<4;j++)p.obj[wall+j].size.x=18;
            panel(&p,vec(8.8f,0,0),vec(.14f,11,2.90f),0xb6b3a6);
            panel(&p,vec(8.69f,0,0),vec(.10f,11,1.08f),0x536e70);
            panel(&p,vec(8.61f,0,1.08f),vec(.07f,11,.052f),0x4c5b5c);
            panel(&p,vec(8.8f,0,5.55f),vec(.14f,11,1.8f),0xb6b3a6);
            panel(&p,vec(8.72f,0,2.90f),vec(.11f,11,.12f),0x4c5b5c);
            for(int j=0;j<5;j++)
                panel(&p,vec(8.72f,4.51f-1.89f*j,2.90f),vec(.11f,.12f,2.66f),0x4c5b5c);
        }
        lstrcpyW(p.drama.direction,L"林舟和林夏合抬木箱，准备放上工作台，留意脚下。");
        lstrcpyW(p.drama.roles[0].goal,L"搬到左侧工作台，失衡时先护住同伴和箱子。");
        p.cam[0]=(Camera){.eye={4.02f,-2.55f,1.70f},.yaw=57,.pitch=-10,.fov=30};
        p.cam[1]=(Camera){.eye={2.67f,1.34f,1.20f},.yaw=117,.pitch=-7,.fov=32};
        if(guard)p.cam[1]=(Camera){.eye={-1.19f,-1.66f,1.07f},.yaw=-53,.pitch=-6,.fov=68};
        static WCHAR msg[224],file[48],csv[48],avi[48];
        if(guard&&!k&&!saveProject(L"Protect-stage.ehp",&p))return FALSE;
        if(!guard&&k==1&&!saveProject(L"Tandem-stage.ehp",&p))return FALSE;
        if(!planTeam(&p,0,0,0,0,strategy,msg)){logLine(msg);return FALSE;}
        TeamLift *t=&p.routes[2].team;
        Camera *cam=p.cam;
        // Track the approach and departure, hold through the stumble.
        for(int a=0;a<4;a++){
            int f=a==0?105:a==1?186:a==2?239:p.frames-57;
            Vec eye=cam->eye;
            eye.x+=a==0?.87f:a==3&&!t->crossing.lower?-1.11f:0;
            if(setKey(cam->keys,&cam->count,f,(Pose){eye,cam->yaw,cam->pitch},0)<0)return FALSE;
        }
        int start=p.drama.beats[2].first+rounded((patches?t->crossing.onset:(t->seconds+TEAM_START-TEAM_FINISH)*.5f)*p.fps);
        if(guard){
            start=p.drama.beats[2].first+rounded(teamSample(t,1).motion.settled*p.fps);
            wsprintfW(msg,L"Protect mask %d, resting frame %d\r\n",t->crossing.knees,start);logLine(msg);
            if(t->crossing.knees!=(k==2?3:1))return FALSE;
            Pose close={vec(2.83f,-1.92f,1.16f),57,-11.5f};
            Camera *reverse=cam+1;
            Pose wide={reverse->eye,reverse->yaw,reverse->pitch};
            Pose ground={vec(-1.064f,-.57f,.432f),-62,-4.7f};
            if(setKey(reverse->keys,&reverse->count,start-68,wide,0)<0||
               setKey(reverse->keys,&reverse->count,start+10,ground,0)<0||
               setKey(reverse->keys,&reverse->count,start+50,ground,0)<0||
               setKey(reverse->keys,&reverse->count,start+92,wide,0)<0)return FALSE;
            if(setKey(cam->keys,&cam->count,start+16,close,0)<0||
               setKey(cam->keys,&cam->count,start+42,close,0)<0||
               setKey(cam->keys,&cam->count,start+83,(Pose){cam->eye,cam->yaw,cam->pitch},0)<0)return FALSE;
        }
        wsprintfW(msg,L"%s %d frames, stride %d, contact %d, floor %d\r\n",names[k],p.frames,
            t->crossing.stride,start,t->crossing.lower);logLine(msg);
        wsprintfW(file,L"%s.ehp",names[k]);wsprintfW(csv,L"%s.csv",names[k]);wsprintfW(avi,L"%s.avi",names[k]);
        if(!saveProject(file,&p)||!(guard?protectionReadings(&p,csv):tandemReadings(&p,csv)))return FALSE;
        if(stills&&guard){
            int shots[]={start,start+7,start+12,start+18,start+25,start+32,start+44,start+53,start+63,start+78,p.frames-1};
            if(!pairedStills(s,&p,names[k],shots,COUNT(shots)))return FALSE;
        }else if(stills){
            int shots[]={0,start,start+6,start+10,start+17,start+32,start+56,p.frames-1};
            if(!pairedStills(s,&p,names[k],shots,COUNT(shots)))return FALSE;
        }else{
            if(!guard&&((t->crossing.stride>0)!=(k>0)||t->crossing.lower!=(k>=2)))return FALSE;
            if(!film(s,&p,file,avi,0))return FALSE;
            if(guard&&!k&&!film(s,&p,file,L"Protect-detail.avi",1))return FALSE;
            logLine(L"Tandem project, force traces, AVI index and reverse seeks PASS\r\n");
        }
    }
    return TRUE;
}
static BOOL skidScene(Project *p,int k){
    if(!castZhou(p)||!addCarrySet(p,0,0)||!castLin(p))return FALSE;
    p->obj[4].base=(Pose){vec(0,k==3?-1.62f:-.94f,0),0};
    p->obj[BOX_INDEX].base.pose=20;
    p->obj[BOX_INDEX].appearance=k==2;
    panel(p,vec(0,0,-.1f),vec(16,12,.10f),0x968b7e);
    panel(p,vec(0,-2.6f,0),vec(14,.10f,5),0x728486);
    panel(p,vec(0,-2.53f,0),vec(14,.05f,.11f),0x424f52);
    workshop(p);
    p->lightAngle=-33;
    lstrcpyW(p->drama.direction,L"林舟正在搬箱，脚下突然打滑。林夏在他身后。");
    lstrcpyW(p->drama.roles[0].goal,L"把箱子送上另一张工作台，失衡时先稳住身体。");
    p->cam[0]=(Camera){.eye={3.11f,3.77f,1.95f},.yaw=142,.pitch=-12,.fov=31};
    p->cam[1]=(Camera){.eye={2.46f,.82f,1.57f},.yaw=115,.pitch=-8,.fov=30};
    return validProject(p);
}

// In the continuous take the support model changes at the pickup.
// Report each person's total vertical load on the cargo in both acts.
static BOOL sequenceReadings(const Project *p){
    static const WCHAR path[]=L"Skid-return.csv",part[]=L"Skid-return.csv.part";
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    static const char header[]="frame,mass,zhou,lin,base,state\r\n";
    BOOL ok=writeAll(h,header,sizeof header-1);
    const Beat *b=p->drama.beats,*both=b+3;
    const Route *r=p->routes;
    const TeamLift *team=&r[3].team;
    for(int f=0;ok&&f<p->frames;f++){
        float lead=0,other=0;
        int state=5;
        if(f<=b->last){
            float phase=beatPhase(b,f),t=skidTime(r,phase);
            Skid s=skidAt(r,t);
            lead=haulLoad(b,r,phase).force;
            state=t<0?(phase*r->carry.seconds<2.5f?0:1):s.release?(s.box.hit?4:3):2;
        }else if(f>=both->first){
            float phase=beatPhase(both,f);
            TeamState q=teamSample(team,phase);
            lead=q.force[0];other=q.force[1];
            state=q.bottom<.001f?6:q.bottom>.4f&&q.support>0?9:teamProgress(team,phase)>0?8:7;
        }
        float z=placedCargo(p,p->obj+BOX_INDEX,f).position.z;
        WCHAR wide[96];char row[96];
        int n=wsprintfW(wide,L"%d,%d,%d,%d,%d,%d\r\n",f,rounded(team->mass),
            rounded(lead),rounded(other),rounded(z*1000),state);
        for(int j=0;j<n;j++)row[j]=(char)wide[j];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,path,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
BOOL skidFilm(Surface *s,BOOL stills){
    static Project p;
    static const WCHAR *names[]={L"Skid-save",L"Skid-solo",L"Skid-wet",L"Skid-late"};
    for(int k=0;k<COUNT(names);k++){
        WCHAR msg[224]={0},file[48],csv[48],avi[48];
        if(!skidScene(&p,k))return FALSE;
        if(!k&&!saveProject(L"Skid-stage.ehp",&p))return FALSE;
        if(!planSkid(&p,0,0,0,0,k!=1,msg)){logLine(msg);return FALSE;}
        Route *r=p.routes;
        int start=rounded((testStart(r)-.18f)*p.fps);
        Skid q=skidAt(r,4);
        wsprintfW(msg,L"%s %d frames, start %d, capacity %d g, contact %d ms, release %d ms\r\n",
            names[k],p.frames,start,rounded(r->carry.capacity*1000),rounded(q.arm.first*1000),rounded(q.release*1000));
        logLine(msg);
        wsprintfW(file,L"%s.ehp",names[k]);wsprintfW(csv,L"%s.csv",names[k]);wsprintfW(avi,L"%s.avi",names[k]);
        if(!saveProject(file,&p)||!skidReadings(&p,csv))return FALSE;
        if(stills){
            int shots[]={0,start,start+14,start+21,start+26,start+31,start+42,start+54,p.frames-1};
            if(!pairedStills(s,&p,names[k],shots,COUNT(shots)))return FALSE;
        }else{
            if(dropped(r)!=(k!=0)||(q.arm.first!=0)!=(k==0||k==2))return FALSE;
            if(!film(s,&p,file,avi,0))return FALSE;
            if(!k&&!film(s,&p,file,L"Skid-detail.avi",1))return FALSE;
            logLine(L"Skid project, force traces, AVI index and reverse seeks PASS\r\n");
        }
        if(k==2){
            // Continue the wet-handle take without teleporting or squaring
            // the fallen box. Both actors must walk to its actual rails.
            if(!planTeam(&p,0,p.obj[4].id,p.obj[BOX_INDEX].id,p.frames,FALSE,msg)){logLine(msg);return FALSE;}
            int first=p.drama.beats[3].first;
            wsprintfW(msg,L"Skid-return %d frames, shared pickup starts at %d\r\n",p.frames,first);
            logLine(msg);
            Camera *c=p.cam;
            const TeamLift *team=&p.routes[3].team;
            const Key follow[]={
                {p.drama.beats[0].last,0,{c->eye,c->yaw,c->pitch}},
                {first-54,0,{{3.99f,3.35f,2.70f},125,-20}},
                {first,0,{add(team->start,vec(3.90f,1.97f,2.15f)),117,-16}},
                {first+32,0,{add(team->start,vec(2.40f,2.20f,2.60f)),132,-32}},
                {first+45,0,{add(team->start,vec(2.40f,2.20f,2.60f)),132,-32}},
                {first+83,0,{add(team->start,vec(3.90f,1.8f,1.96f)),115,-13}},
                {p.frames-68,0,{add(team->end,vec(3.90f,1.8f,1.96f)),115,-13}}
            };
            for(int a=0;a<COUNT(follow);a++)if(setKey(c->keys,&c->count,follow[a].frame,follow[a].pose,0)<0)return FALSE;
            if(!saveProject(L"Skid-return.ehp",&p)||!sequenceReadings(&p))return FALSE;
            if(stills){
                int shots[]={first-24,first+34,first+75,first+126,p.frames-40};
                if(!pairedStills(s,&p,L"Skid-return",shots,COUNT(shots)))return FALSE;
            }else if(!film(s,&p,L"Skid-return.ehp",L"Skid-return.avi",0))return FALSE;
        }
    }
    return TRUE;
}

static BOOL braceScene(Project *p){
    if(!castZhou(p)||!castLin(p))return FALSE;
    p->obj[0].base=(Pose){vec(0,-.395f,0),0};
    p->obj[1].base=(Pose){vec(0,1.07f,0),180};
    panel(p,vec(0,0,-.1f),vec(16,12,.10f),0x968b7e);
    panel(p,vec(0,-2.4f,0),vec(14,.10f,5),0x728486);
    workshop(p);
    p->lightAngle=-47;
    lstrcpyW(p->drama.roles[1].goal,L"观察林舟的脚步，留意他是否需要帮助。");
    lstrcpyW(p->drama.direction,L"两人在工坊碰面，林舟脚下一晃。");
    p->cam[0]=(Camera){.eye={3.31f,.81f,1.24f},.yaw=102,.pitch=-5,.fov=36};
    p->cam[1]=(Camera){.eye={1.53f,.75f,1.41f},.yaw=121,.pitch=-2,.fov=35};
    return validProject(p);
}
static BOOL braceReadings(const Project *p,const WCHAR *path){
    WCHAR part[64];wsprintfW(part,L"%s.part",path);
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    static const char header[]="frame,forward,drop,normal,upward,indent,recoil,state\r\n";
    BOOL ok=writeAll(h,header,sizeof header-1);
    const Beat *b=p->drama.beats+2;
    for(int f=0;ok&&f<p->frames;f++){
        BraceState q=braceAt(&p->routes[2].brace,(float)(f-b->first)/p->fps);
        int state=f<b->first?0:q.time<0?1:q.time>=2.55f?7:q.normal>0?4:
            q.first&&q.reach>0?5:q.time>=1.60f?6:q.reach>0?3:2;
        WCHAR wide[112];char row[112];
        int n=wsprintfW(wide,L"%d,%d,%d,%d,%d,%d,%d,%d\r\n",f,rounded(q.travel*1000),rounded(q.drop*1000),
            rounded(q.normal),rounded(clamp(q.friction,0,320)),rounded(q.indent*10000),rounded(q.back*1000),state);
        for(int j=0;j<n;j++)row[j]=(char)wide[j];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,path,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
BOOL braceFilm(Surface *s,BOOL stills){
    static Project p;
    for(int assist=1;assist>=0;assist--){
        WCHAR msg[196]={0};
        if(!braceScene(&p))return FALSE;
        if(assist&&!saveProject(L"Brace-stage.ehp",&p))return FALSE;
        if(!planBrace(&p,0,0,0,assist,msg)){logLine(msg);return FALSE;}
        int start=p.drama.beats[2].first;
        wsprintfW(msg,L"Brace %d frames, start at %d, assist %d\r\n",p.frames,start,assist);logLine(msg);
        const WCHAR *file=assist?L"Brace-catch.ehp":L"Brace-solo.ehp";
        if(!saveProject(file,&p)||!braceReadings(&p,assist?L"Brace-catch.csv":L"Brace-solo.csv"))return FALSE;
        if(stills){
            int shots[]={0,start,start+19,start+21,start+23,start+25,start+29,start+34,start+43,start+53,start+63,start+84};
            if(!pairedStills(s,&p,assist?L"Catch":L"Solo",shots,assist?COUNT(shots):8))return FALSE;
        }else{
            if(!film(s,&p,file,assist?L"Brace-catch.avi":L"Brace-solo.avi",0))return FALSE;
            if(assist&&!film(s,&p,file,L"Brace-detail.avi",1))return FALSE;
            logLine(L"Brace EHP, film index and reverse seeks PASS\r\n");
        }
    }
    return TRUE;
}

static BOOL balanceReadings(const Project *p,const WCHAR *path,int material){
    WCHAR part[80];wsprintfW(part,L"%s.part",path);
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    const char header[]="frame,cloth,normal,shear,indent,palm,slip,impulse,travel,drop,give,step,state\r\n";
    BOOL ok=writeAll(h,header,sizeof header-1);
    const Beat *b=p->drama.beats+2;
    const Brace *pair=&p->routes[2].brace;
    for(int f=0;ok&&f<p->frames;f++){
        BraceState q=braceAt(pair,(float)(f-b->first)/p->fps);
        BodyMotion stance={0};
        bracePosture(&stance,&q,pair,1);
        int state=f<b->first?0:q.time<0?1:q.time>=2.55f?7:q.normal>0?4:
            q.first&&q.reach>0?5:q.time>=1.60f?6:q.reach>0?3:2;
        WCHAR line[172];char row[172];
        int n=wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
            f,material,rounded(q.normal),rounded(q.friction),rounded(q.indent*10000),
            rounded(q.pad.palm*10000),rounded(q.pad.distance*1000),rounded(q.impulse*10),
            rounded(q.travel*1000),rounded(q.drop*1000),rounded(q.give*1000),
            rounded(-stance.leg[0].sole.y*1000),state);
        for(int k=0;k<n;k++)row[k]=(char)line[k];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,path,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
BOOL balanceFilm(Surface *s,BOOL stills){
    static Project p;
    static const WCHAR *const names[]={L"Balance-cloth",L"Balance-slick",L"Balance-solo"};
    for(int mode=0;mode<3;mode++){
        if(!braceScene(&p))return FALSE;
        // Both materials share the exact same hand camera and approach.
        p.cam[1]=(Camera){.eye={.97f,.50f,1.32f},.yaw=119,.pitch=-3,.fov=32};
        if(!mode&&!saveProject(L"Balance-stage.ehp",&p))return FALSE;
        if(!planBrace(&p,0,0,0,mode!=2,NULL))return FALSE;
        p.routes[2].brace.slick=mode==1;
        WCHAR file[68],path[68];
        wsprintfW(file,L"%s.ehp",names[mode]);
        wsprintfW(path,L"%s.csv",names[mode]);
        if(!validProject(&p)||!saveProject(file,&p)||!balanceReadings(&p,path,mode))return FALSE;
        int first=p.drama.beats[2].first;
        if(stills){
            int shots[]={first+21,first+25,first+27,first+30,first+34,first+38,first+43,first+49,first+62};
            if(!pairedStills(s,&p,names[mode],shots,mode==2?5:COUNT(shots)))return FALSE;
        }else{
            wsprintfW(path,L"%s.avi",names[mode]);
            if(!film(s,&p,file,path,0))return FALSE;
            if(mode!=2){
                wsprintfW(path,L"%s-detail.avi",names[mode]);
                if(!film(s,&p,file,path,1))return FALSE;
            }
        }
        wsprintfW(path,L"%s %d frames, brace starts at %d\r\n",names[mode],p.frames,first);
        logLine(path);
    }
    logLine(L"Balance matched takes, pressure, slip, impulse and recovery PASS\r\n");
    return TRUE;
}

// Matched push measurements. Force, angle and active moment in tenths,
// motor activity in thousandths, offsets in mm and residual in micro N m s.
static int muscleRow(WCHAR *line,int frame,int state,const Exchange *x,const Brace *pair,int step,int drop){
    const LinkSystem *s=x->body;
    const Motor *m=s->muscle+THORAX;
    Vec rot=mul(s->angle[THORAX],10/DEG);
    return wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
        frame,pair->event,rounded(x->lateral*10),rounded(-x->force*10),rounded(x->state.friction*10),
        rounded(rot.x),rounded(rot.y),rounded(rot.z),rounded(m->positive.x*1000),rounded(m->negative.x*1000),
        rounded(m->torque.x*10),rounded(motorLevel(s->muscle+HIP_RING)*1000),
        rounded(motorLevel(s->muscle+TIBIA_L+1-x->swing[0])*1000),-step,drop,
        rounded(x->defect*1.e6f),state);
}
// Per-frame SI measurements. Tenths for forces, degrees and torque,
// milli N m s for the momentum budget and micro N m s for peak error.
// The near hand of the partner holds the subject's right sleeve.
static BOOL torqueReadings(const Project *p,const WCHAR *path){
    WCHAR part[80];wsprintfW(part,L"%s.part",path);
    HANDLE h=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return FALSE;
    static const char header[]="frame,event,force,torque,chest,pelvis,partner,spinA,spinB,ground,error,stepA,stepB,thumb,index,middle,ring,little,palm,normal,other,state\r\n";
    static const char muscle[]="frame,event,fx,fy,fz,pitch,roll,yaw,extensor,flexor,torque,hip,knee,step,drop,error,state\r\n";
    const Beat *b=p->drama.beats+2;
    const Brace *pair=&p->routes[2].brace;
    BOOL ok=oblique(pair)?writeAll(h,muscle,sizeof muscle-1):writeAll(h,header,sizeof header-1);
    for(int f=0;ok&&f<p->frames;f++){
        const Exchange *x=exchangeAt(pair,(float)(f-b->first)/p->fps-.60f);
        const BraceState *q=&x->state;
        const LinkSystem *a=x->body,*peer=a+1;
        int state=f<b->first?0:q->time<0?1:q->time>=2.58f?6:q->normal>0?3:
            q->first&&q->reach>0?4:q->first?5:2;
        int step[2],drop=0;
        for(int k=0;k<2;k++){
            BodyMotion stance={0};
            bracePosture(&stance,q,pair,k);
            if(!k)drop=rounded(-stance.center.z*1000);
            step[k]=rounded(stance.leg[x->swing[k]].sole.y*1000);
        }
        const FingerPad *pad=x->hand[1].pad;
        WCHAR line[256];char row[256];
        int n=oblique(pair)?muscleRow(line,f,state,x,pair,step[0],drop):
            wsprintfW(line,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
            f,pair->event,rounded(x->force*10),rounded(-x->torque*10),rounded(a->angle[THORAX].z*10/DEG),
            rounded(a->angle[HIP_RING].z*10/DEG),rounded(peer->angle[THORAX].z*10/DEG),
            rounded(totalSpin(a)*1000),rounded(totalSpin(peer)*1000),rounded((a->ground.z+peer->ground.z)*1000),
            rounded(x->defect*1.e6f),step[0],step[1],
            rounded(pad[0].pressure*10),rounded(pad[1].pressure*10),rounded(pad[2].pressure*10),
            rounded(pad[3].pressure*10),rounded(pad[4].pressure*10),rounded(pad[5].pressure*10),
            rounded(x->hand[1].normal*10),rounded(x->hand[0].normal*10),state);
        for(int k=0;k<n;k++)row[k]=(char)line[k];
        ok=writeAll(h,row,(U32)n);
    }
    if(ok)return finishFile(h,part,path,TRUE);
    CloseHandle(h);DeleteFileW(part);return FALSE;
}
BOOL torqueFilm(Surface *s,BOOL stills){
    static Project p;
    static const WCHAR *const names[]={L"Torque-catch",L"Torque-push",L"Torque-pull",L"Torque-hit"};
    for(int mode=0;mode<COUNT(names);mode++){
        if(!braceScene(&p))return FALSE;
        if(!mode&&!saveProject(L"Torque-stage.ehp",&p))return FALSE;
        Brace marks={.event=mode};
        // Begin at the marks so all four efforts share a time origin.
        p.obj[1].base.position.y=p.obj[0].base.position.y+handGap(&marks);
        p.cam[1]=(Camera){.eye={.98f,.15f,1.37f},.yaw=116,.pitch=-6,.fov=27};
        lstrcpyW(p.drama.direction,L"工坊里，两人排练施力、接力和站稳。");
        lstrcpyW(p.drama.roles[1].goal,L"配合对方的动作，收力后恢复平衡。");
        if(!planExchange(&p,0,0,0,TRUE,mode,0,NULL))return FALSE;
        WCHAR file[68],path[80];
        wsprintfW(file,L"%s.ehp",names[mode]);
        wsprintfW(path,L"%s.csv",names[mode]);
        if(!validProject(&p)||!saveProject(file,&p)||!torqueReadings(&p,path))return FALSE;
        int first=p.drama.beats[2].first;
        if(stills){
            int shots[]={first+25,first+30,first+35,first+41,first+48};
            if(!pairedStills(s,&p,names[mode],shots,COUNT(shots)))return FALSE;
        }else{
            wsprintfW(path,L"%s.avi",names[mode]);
            if(!film(s,&p,file,path,0))return FALSE;
            if(mode==PARTNER_PULL&&!film(s,&p,file,L"Torque-detail.avi",1))return FALSE;
        }
        wsprintfW(path,L"%s %d frames, starts at %d\r\n",names[mode],p.frames,first);
        logLine(path);
    }
    logLine(L"Torque, digit forces, foot plants and recovery PASS\r\n");
    return TRUE;
}
BOOL muscleFilm(Surface *s,BOOL stills){
    static Project p;
    static const WCHAR *const names[]={L"Muscle-react",L"Muscle-ready"};
    for(int mode=0;mode<COUNT(names);mode++){
        if(!braceScene(&p))return FALSE;
        Brace marks={.event=mode?PREPARED_PUSH:OBLIQUE_PUSH};
        p.obj[1].base.position.y=p.obj[0].base.position.y+handGap(&marks);
        p.cam[0].yaw=106;
        p.cam[1]=(Camera){.eye={1.86f,.96f,1.60f},.yaw=122,.pitch=-8,.fov=32};
        lstrcpyW(p.drama.direction,L"在工坊里排练同一记斜推，观察预先绷紧怎样影响回正和补步。");
        lstrcpyW(p.drama.roles[1].goal,L"向斜后方推对方肩膀，收力后稳住自己的脚步。");
        if(!mode&&!saveProject(L"Muscle-stage.ehp",&p))return FALSE;
        if(!planExchange(&p,0,0,0,TRUE,marks.event,0,NULL))return FALSE;
        WCHAR file[64],path[80];
        wsprintfW(file,L"%s.ehp",names[mode]);
        wsprintfW(path,L"%s.csv",names[mode]);
        if(!validProject(&p)||!saveProject(file,&p)||!torqueReadings(&p,path))return FALSE;
        int first=p.drama.beats[2].first;
        if(stills){
            int shots[]={first+22,first+27,first+35,first+44,first+75};
            if(!pairedStills(s,&p,names[mode],shots,COUNT(shots)))return FALSE;
        }else for(int lens=0;lens<2;lens++){
            wsprintfW(path,lens?L"%s-angle.avi":L"%s.avi",names[mode]);
            if(!film(s,&p,file,path,lens))return FALSE;
        }
        wsprintfW(path,L"%s %d frames, starts at %d\r\n",names[mode],p.frames,first);
        logLine(path);
    }
    logLine(L"Oblique push, preactivation, reflex and recovery PASS\r\n");
    return TRUE;
}

static BOOL recoveryReadings(const Project *p,const WCHAR *path){
    WCHAR part[80];wsprintfW(part,L"%s.part",path);
    HANDLE file=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return FALSE;
    static const char header[]="frame,event,level,wall,fx,fy,fz,heelL,insideL,outsideL,toesL,heelR,insideR,outsideR,toesR,kneeL,kneeR,armL,armR,stretchL,stretchR,torqueL,torqueR,steps,turn,normal,shear,x,y,speed,error,copX,copY,swing,kPaHeelL,kPaInsideL,kPaOutsideL,kPaToesL,kPaHeelR,kPaInsideR,kPaOutsideR,kPaToesR\r\n";
    BOOL ok=writeAll(file,header,sizeof header-1);
    const Brace *pair=&p->routes[2].brace;
    for(int f=0;ok&&f<p->frames;f++){
        float t=(float)(f-p->drama.beats[2].first)/p->fps-.6f;
        const Exchange *x=exchangeAt(pair,clamp(t,.00001f,3.4f));
        const struct Recovery *r=&x->balance;
        const struct Sole *l=r->shoe,*h=l+1;
        const Motor *k=x->body->muscle+TIBIA_L;
        const struct Tendon *a=k[0].path,*b=k[1].path;
        const float values[]={
            (float)f,(float)pair->event,(float)pair->level,pair->wallId?1.f:0.f,
            x->lateral*10,-x->force*10,x->state.friction*10,
            l->heel,l->inner,l->outer,l->toes,h->heel,h->inner,h->outer,h->toes,
            a->tension,b->tension,a->arm*10000,b->arm*10000,a->stretch*1000000,b->stretch*1000000,
            k[0].torque.x*100,k[1].torque.x*100,(float)r->steps,r->heading*10,
            r->normal*10,r->shear*10,r->center.x*1000,r->center.y*1000,
            root(dot(r->speed,r->speed))*1000,x->defect*1000000,
            r->cop.x*1000,r->cop.y*1000,r->flight>0?(float)(1+r->side):0,
            l->pressure[0],l->pressure[1],l->pressure[2],l->pressure[3],
            h->pressure[0],h->pressure[1],h->pressure[2],h->pressure[3]
        };
        char row[512];int n=0;
        for(int i=0;i<COUNT(values);i++){
            WCHAR number[20];int count=wsprintfW(number,L"%d",rounded(values[i]));
            if(i)row[n++]=',';
            for(int j=0;j<count;j++)row[n++]=(char)number[j];
        }
        row[n++]='\r';row[n++]='\n';
        ok=writeAll(file,row,(U32)n);
    }
    if(ok)return finishFile(file,part,path,TRUE);
    CloseHandle(file);DeleteFileW(part);return FALSE;
}
BOOL recoveryFilm(Surface *s,BOOL stills){
    static Project p;
    static const WCHAR *const names[]={
        L"Step-push-light",L"Step-push-medium",L"Step-push",
        L"Step-pull-light",L"Step-pull-medium",L"Step-pull",
        L"Step-hit-light",L"Step-hit-medium",L"Step-hit",L"Step-wall"};
    for(int i=0;i<COUNT(names);i++){
        BOOL wall=i==COUNT(names)-1;
        int level=wall?3:1+i%3;
        if(stills&&level!=3)continue;
        if(!braceScene(&p))return FALSE;
        p.obj[1].base.position.y=p.obj[0].base.position.y+.67f;
        p.cam[0]=(Camera){.eye={2.76f,1.96f,1.38f},.yaw=126,.pitch=-7,.fov=36};
        p.cam[1]=(Camera){.eye={1.10f,-2.06f,1.79f},.yaw=43,.pitch=-14,.fov=38};
        if(wall)panel(&p,vec(-.75f,-.42f,0),vec(.12f,3.8f,2.38f),0x94a8ae);
        lstrcpyW(p.drama.direction,L"同一工坊内，林舟应对轻重不同的推拉和偏撞，重新站稳。");
        lstrcpyW(p.drama.roles[1].goal,L"配合动作，及时放开对方的衣袖，给他留下恢复平衡的空间。");
        if((!i||wall)&&!saveProject(wall?L"Step-panel.ehp":L"Step-stage.ehp",&p))return FALSE;
        int event=wall?OFF_AXIS_HIT:PARTNER_PUSH+i/3;
        WCHAR msg[192]={0},file[64],path[76];
        if(!planEffort(&p,0,0,0,TRUE,event,1,level,msg)){logLine(msg);return FALSE;}
        const Brace *pair=&p.routes[2].brace;
        const struct Recovery *end=&exchangeAt(pair,3.4f)->balance;
        if(wall!=!!end->release)return FALSE;
        wsprintfW(file,L"%s.ehp",names[i]);wsprintfW(path,L"%s.csv",names[i]);
        if(!validProject(&p)||!saveProject(file,&p)||!recoveryReadings(&p,path))return FALSE;
        int first=p.drama.beats[2].first;
        if(stills){
            int frames[]={first+28,first+34,first+40,first+46,first+54,first+78};
            if(!pairedStills(s,&p,names[i],frames,COUNT(frames)))return FALSE;
        }else{
            wsprintfW(path,L"%s.avi",names[i]);
            if(!film(s,&p,file,path,0))return FALSE;
            if(wall&&!film(s,&p,file,L"Step-hand.avi",1))return FALSE;
        }
        wsprintfW(path,L"%s %d frames, starts at %d\r\n",names[i],p.frames,first);
        logLine(path);
    }
    logLine(L"Graded effort, pressure, knee tendons, foot plants and wall support PASS\r\n");
    return TRUE;
}

static BOOL fallReadings(const Project *p,const WCHAR *path){
    WCHAR part[80];wsprintfW(part,L"%s.part",path);
    HANDLE file=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return FALSE;
    static const char header[]="frame,grip,force,x,y,hip,palmL,palmR,kneeL,kneeR,feet,guard,deep,fascia,skin,turn,step,fall,error\r\n";
    BOOL ok=writeAll(file,header,sizeof header-1);
    const Brace *pair=&p->routes[2].brace;
    for(int i=0;ok&&i<p->frames;i++){
        float t=clamp((float)(i-p->drama.beats[2].first)/p->fps-.6f,.00001f,3.4f);
        const Exchange *x=exchangeAt(pair,t);
        const struct Recovery *r=&x->balance;
        const Fall *f=&r->fall;
        const FibreBand *band=x->body->field.side[pair->mirror?0:1]+SOFT_UPPER;
        // Material mark on the anterior surface of the leading upper arm.
        float slide[3];
        const FibreLayer *layers[]={&band->muscle,&band->fascia,&band->skin};
        for(int j=0;j<3;j++)slide[j]=fibreOffset(layers[j],.24f,0,1,.05f).z*1000000;
        const float values[]={(float)i,1000*pair->soleGrip,10*root(x->force*x->force+x->lateral*x->lateral),
            r->center.x*1000,r->center.y*1000,(.994f-x->state.drop)*pair->height[0]*1000,
            f->palm[0],f->palm[1],f->pad[0],f->pad[1],r->shoe[0].normal+r->shoe[1].normal,
            f->guard*1000,slide[0],slide[1],slide[2],r->heading*10,(float)r->steps,
            (float)(!f->start?0:!f->impact?1:f->rise>=1?4:f->rise>0?3:2),x->defect*1000000};
        char row[256];int n=0;
        for(int k=0;k<COUNT(values);k++){
            WCHAR number[20];int len=wsprintfW(number,L"%d",rounded(values[k]));
            if(k)row[n++]=',';
            for(int j=0;j<len;j++)row[n++]=(char)number[j];
        }
        row[n++]='\r';row[n++]='\n';
        ok=writeAll(file,row,(U32)n);
    }
    if(ok)return finishFile(file,part,path,TRUE);
    CloseHandle(file);DeleteFileW(part);return FALSE;
}
BOOL fallFilm(Surface *s,BOOL stills){
    static Project p;
    for(int wet=stills?1:0;wet<=1;wet++){
        if(!braceScene(&p))return FALSE;
        p.obj[1].base.position.y=p.obj[0].base.position.y+.67f;
        int patch=insertObject(&p,GROUND,vec(-.27f,-.58f,.001f));
        if(patch<0)return FALSE;
        p.obj[patch].size=vec(.59f,.67f,1);p.obj[patch].appearance=wet;
        p.obj[patch].color=0x968b7e;
        p.cam[0]=(Camera){.eye={-2.02f,2.73f,1.03f},.yaw=-153,.pitch=-3,.fov=36};
        p.cam[1]=(Camera){.eye={-1.78f,-2.17f,.86f},.yaw=-30,.pitch=-18,.fov=40};
        lstrcpyW(p.drama.direction,L"观察同一次偏撞后，落脚处的干湿如何影响林舟的保护动作。");
        WCHAR msg[192]={0};
        if(!saveProject(wet?L"Fall-stage.ehp":L"Fall-clear.ehp",&p))return FALSE;
        if(!planEffort(&p,0,0,0,TRUE,OFF_AXIS_HIT,1,3,msg)){logLine(msg);return FALSE;}
        const Brace *pair=&p.routes[2].brace;
        const Fall *end=&exchangeAt(pair,3.4f)->balance.fall;
        wsprintfW(msg,L"Fall grip %d, stop %d mm onset %d ms impact %d ms peak %d N\r\n",
            rounded(pair->soleGrip*1000),rounded(end->stop*1000),rounded(end->start*1000),
            rounded(end->impact*1000),rounded(end->peak));
        logLine(msg);
        const WCHAR *file=wet?L"Fall-wet.ehp":L"Fall-dry.ehp";
        if(!validProject(&p)||!saveProject(file,&p)||!fallReadings(&p,wet?L"Fall-wet.csv":L"Fall-dry.csv"))return FALSE;
        if(wet!=!!end->impact)return FALSE;
        if(stills){
            int frames[]={61,65,68,71,74,80,85,90,97,106,118};
            if(!takeStills(s,&p,L"Fall",frames,COUNT(frames),3))return FALSE;
        }else{
            if(!film(s,&p,file,wet?L"Fall-wet.avi":L"Fall-dry.avi",0))return FALSE;
            if(wet&&!film(s,&p,file,L"Fall-hands.avi",1))return FALSE;
            if(wet&&!film(s,&p,file,L"Fall-muscles.avi",2))return FALSE;
        }
    }
    logLine(L"Fall and protective contacts PASS\r\n");return TRUE;
}

static BOOL dropReadings(const Project *p,const WCHAR *name){
    static DropMap m;
    WCHAR path[64],part[64];
    wsprintfW(path,L"%s.csv",name);wsprintfW(part,L"%s.csv.part",name);
    HANDLE file=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return FALSE;
    static const char header[]="frame,hip,head,travel,speed,energy,support,contacts,box,mask,guard,region,core,fascia,skin,spread,direction,level\r\n";
    static const char extra[]=",strategy,phase,tets,minJ,maxJ,volumeError,palms,feet,"
        "bodyTets,bodyMinJ,bodyMaxJ,bodyError,clothSites,clothIndent,clothSlip,kneeMoment,elbowMoment\r\n";
    BOOL rise=p->routes[0].drop.rise;
    BOOL ok=writeAll(file,header,sizeof header-(rise?3:1));
    if(ok&&rise)ok=writeAll(file,extra,sizeof extra-1);
    // Track one material sample throughout the take, including rebound.
    float peak=0;
    int region=0;
    for(int frame=0;frame<p->frames;frame++){
        const DropSample *f=dropPose(p,0,p->drama.beats,frame,&m);
        for(int i=0;i<D_COUNT;i++)if(f->pad[i].skin>peak&&i<D_ANKLE){
            region=i;peak=f->pad[i].skin;
        }
    }
    for(int frame=0;ok&&frame<p->frames;frame++){
        const DropSample *f=dropPose(p,0,p->drama.beats,frame,&m);
        int mask=0;
        for(int j=0;j<D_COUNT;j++)if(f->pad[j].force>0)mask|=1<<j;
        const Cushion *q=f->pad+region;
        float swell=q->skin>.00001f?m.gel[region].bulge:0;
        WCHAR data[360];char row[360];
        // Integrate impulses over the displayed interval instead of
        // picking a single 240 Hz spike from a ten-tick window.
        float support=0;
        int end=frame*DROP_HZ/p->fps;
        int first=frame?(frame-1)*DROP_HZ/p->fps+1:0;
        for(int t=first;t<=end;t++)support+=dropAt(&m.scene,t)->normal;
        support/=end-first+1;
        int n=wsprintfW(data,L"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",
            frame,rounded(500*(f->pos[0].z+f->pos[1].z)),rounded(f->pos[D_HEAD].z*1000),
            rounded(f->travel*1000),rounded(f->speed*1000),rounded(f->energy*10),rounded(support),
            f->contacts,f->blocks,mask,rounded(f->guard*1000),region,rounded(q->depth*1000000),
            rounded(q->fascia*1000000),rounded(q->skin*1000000),rounded(swell*1000000),
            m.scene.cue.direction,m.scene.cue.level);
        if(rise){
            float minJ=1,maxJ=1,error=0;
            for(int j=0;j<m.count;j++){
                const Gel *g=m.gel+m.active[j];
                if(g->minVolume<minJ)minJ=g->minVolume;
                if(g->maxVolume>maxJ)maxJ=g->maxVolume;
                float v=g->volume-1;
                if(v*v>error)error=v*v;
            }
            float hand=0,feet=0;
            for(int k=0;k<2;k++){
                hand+=f->pad[D_HAND+k].force+f->pad[D_WRIST+k].force;
                feet+=f->pad[D_ANKLE+k].force+f->pad[D_TOE+k].force;
            }
            // Neutral respiratory phase makes material comparisons
            // independent of the face track and the active camera.
            SolidStats body=measureEnvelope(&m,0);
            float moment[2]={0};
            for(int j=0;j<2;j++)for(int k=0;k<2;k++){
                float x=f->joint[j][k].moment;
                moment[j]+=x<0?-x:x;
            }
            n-=2;
            n+=wsprintfW(data+n,L",%d,%d,%d,%d,%d,%d,%d,%d",f->strategy,f->phase,
                m.count*GEL_TETS,rounded(minJ*10000),rounded(maxJ*10000),rounded(root(error)*1000000),
                rounded(hand),rounded(feet));
            n+=wsprintfW(data+n,L",%d,%d,%d,%d,%d,%d,%d,%d,%d\r\n",body.tets,
                rounded(body.minJ*10000),rounded(body.maxJ*10000),rounded(body.volumeError*1000000),
                body.contacts,rounded(body.indent*1.e6f),rounded(body.slip*1.e6f),
                rounded(moment[0]*1000),rounded(moment[1]*1000));
        }
        for(int i=0;i<n;i++)row[i]=(char)data[i];
        ok=writeAll(file,row,(U32)n);
    }
    if(ok)return finishFile(file,part,path,TRUE);
    CloseHandle(file);DeleteFileW(part);return FALSE;
}
BOOL tumbleFilm(Surface *s,BOOL stills,BOOL rise){
    static Project p;
    static const WCHAR *const dropNames[]={L"Drop-front",L"Drop-back",L"Drop-left",L"Drop-right",L"Drop-panel"};
    static const WCHAR *const riseNames[]={L"Rise-front",L"Rise-back",L"Rise-left",L"Rise-right",L"Rise-panel"};
    const WCHAR *const *names=rise?riseNames:dropNames;
    for(int i=0;i<COUNT(dropNames);i++){
        if(!castZhou(&p))return FALSE;
        p.obj[0].base=(Pose){0};
        panel(&p,vec(0,0,-.1f),vec(24,24,.10f),0xa99b89);
        panel(&p,vec(0,-3.2f,0),vec(14,.10f,5),0x81929b);
        panel(&p,vec(0,-3.12f,0),vec(14,.06f,.105f),0x424e54);
        panel(&p,vec(-3.8f,0,0),vec(.10f,20,5),0x8c999b);
        panel(&p,vec(-3.72f,0,0),vec(.06f,20,.105f),0x424e54);
        BOOL side=i==2||i==3;
        if(i==4)panel(&p,vec(0,1.05f,0),vec(1.74f,.06f,.96f),0x966546);
        p.lightAngle=-40;
        p.cam[0]=side?(Camera){.eye={0,3.65f,1.86f},.yaw=i==2?167.f:-167.f,.pitch=-16,.fov=34}:
            (Camera){.eye={3.72f,i==1?-1.64f:0,1.83f},.yaw=77,.pitch=-16,.fov=34};
        p.cam[1]=(Camera){.eye={2.10f,1.53f,.69f},.yaw=94,.pitch=-10,.fov=33};
        if(rise){
            Camera *close=p.cam+1;
            setKey(close->keys,&close->count,85,(Pose){close->eye,close->yaw,close->pitch},0);
            setKey(close->keys,&close->count,123,(Pose){vec(2.43f,1.72f,1.11f),105,-11},0);
            setKey(close->keys,&close->count,156,(Pose){vec(2.51f,1.96f,1.58f),109,-7},0);
        }
        if(!i&&!saveProject(rise?L"Rise-stage.ehp":L"Drop-stage.ehp",&p))return FALSE;
        if(!(rise?planRise(&p,0,0,i%4,3):planDrop(&p,0,0,i%4,3))||!validProject(&p))return FALSE;
        WCHAR project[64],video[64];
        wsprintfW(project,L"%s.ehp",names[i]);wsprintfW(video,L"%s.avi",names[i]);
        if(!saveProject(project,&p)||!dropReadings(&p,names[i]))return FALSE;
        logLine(names[i]);logLine(L"\r\n");
        if(stills){
            int frames[]={0,12,15,17,19,24,36,72};
            int poses[]={0,20,72,84,96,105,113,122,130,140,150,161,167,168};
            if(!takeStills(s,&p,names[i],rise?poses:frames,rise?COUNT(poses):COUNT(frames),i==0?3:1))return FALSE;
        }else{
            if(!film(s,&p,project,video,0))return FALSE;
            if(!i&&(!film(s,&p,project,rise?L"Rise-detail.avi":L"Drop-detail.avi",1)||
                    !film(s,&p,project,rise?L"Rise-body.avi":L"Drop-body.avi",2)))return FALSE;
        }
    }
    logLine(L"Free falls and obstacle footage PASS\r\n");
    return TRUE;
}
