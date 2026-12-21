#include "cargo.h"
#include "grip.h"
#include "drama.h"
#include "slip.h"

enum { WIDTH=960, HEIGHT=540, BOX_INDEX=3 };
enum { PILLAR, DROP, CATCH_BOX, DRY };

static BOOL witness(Project *p,int mode){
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
static BOOL stage(Project *p,int mass,int mode){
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

static BOOL film(Surface *s,Project *p,const WCHAR *project,const WCHAR *path,int lens){
    static Movie movie;
    if(!openMovie(&movie,path,p,WIDTH,HEIGHT))return FALSE;
    int last=p->frames-1;
    int probe[]={last,last/2,last/4,3*last/4,0};
    U32 hashes[COUNT(probe)]={0};
    for(int f=0;f<=last;f++){
        // Also sample the probe frames of a resumed prefix, without
        // appending any frame already verified by the movie journal.
        int slot=-1;
        for(int j=0;j<COUNT(probe);j++)if(f==probe[j])slot=j;
        if(f<movie.next&&slot<0)continue;
        loadFilmFrame(s,p,f,lens);
        if(slot>=0)hashes[slot]=digest(s->pixels,WIDTH*HEIGHT*sizeof(U32));
        if(f>=movie.next&&!appendMovie(&movie,s->pixels)){pauseMovie(&movie);return FALSE;}
    }
    if(!finishMovie(&movie)){pauseMovie(&movie);return FALSE;}
    if(!checkMovie(path,WIDTH,HEIGHT,p->fps,p->frames))return FALSE;
    clearTextureCache();
    if(!loadProject(project,p)||!validProject(p)||p->frames!=last+1||
       p->drama.count!=(dropped(p->routes)?2:1)||p->drama.beats[0].action!=HAUL)return FALSE;
    for(int j=0;j<COUNT(probe);j++){
        loadFilmFrame(s,p,probe[j],lens);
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
