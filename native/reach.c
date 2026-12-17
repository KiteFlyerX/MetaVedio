#include "study.h"

// All panes use one performance, including the ordinary F2 posing path.
enum { FRONT_W=640, SIDE_W=544, WIDTH=FRONT_W+2*SIDE_W, HEIGHT=540,
       FIRST=12, LAST=84, PEAK=(FIRST+LAST)/2, FRAMES=96 };
static const WCHAR projectFile[]=L"Zhou-reach.ehp",movieFile[]=L"Zhou-reach.avi";

static BOOL reachProject(Project *p){
    if(!loadProject(L"..\\Zhou-acting.ehp",p)||p->count!=1||
       p->obj[0].type!=ACTOR||!p->profiles[0].photo)return FALSE;
    clearBeats(p);
    p->frames=p->cut=p->night=p->fog=FRAMES;p->fps=24;
    p->lightAngle=-8;
    Object *actor=p->obj;
    actor->base=(Pose){0};actor->count=actor->walk=0;
    p->drama.count=1;
    p->drama.beats[0]=(Beat){actor->id,0,GREET,FIRST,LAST,actor->base,actor->base};
    lstrcpyW(p->drama.direction,L"林舟抬起右臂，向远处挥手，随后放下手臂。");
    // Two neutral walls on the far (-X) side, clear of the key light.
    for(int i=0;i<2;i++){
        int index=insertObject(p,BOX,vec(-5.55f,i?13.f:-11.f,-3.2f));
        if(index<0)return FALSE;
        p->obj[index].color=i?0x96a1a4:0xada79e;
        p->obj[index].size=vec(.06f,24,9);
        Camera *c=p->cam+i;
        *c=(Camera){0};
        c->yaw=i?37.f:117.f;c->fov=i?24.f:31.f;
        c->eye=add(vec(.055f,.08f,i?1.39f:1.305f),turn(vec(0,-2.38f,0),c->yaw));
    }
    return saveProject(projectFile,p);
}
static void panel(U32 *strip,int column,const Surface *s,int x,int y,int w){
    for(int row=0;row<HEIGHT;row++)
        memcpy(strip+row*WIDTH+column,s->pixels+(y+row)*s->w+x,w*sizeof(U32));
}
static BOOL reachFrame(Surface *s,const Project *p,int f,U32 *strip){
    render(s,p,f,0,FRONT_W,HEIGHT);
    panel(strip,0,s,0,0,FRONT_W);
    render(s,p,f,1,SIDE_W,HEIGHT);
    panel(strip,FRONT_W,s,0,0,SIDE_W);
    // Crop a full-size inspector pass so ribs and upper arms remain in
    // the same coordinate frame. Isolating RIBS would hide the humerus.
    Inspection back={PART_BIT(RIBS)|PART_BIT(SPINE)|PART_BIT(ARM_BONES)|PART_BIT(ARM_MUSCLE),
        -1,0,-143,0,1.11f,TRUE};
    inspectBody(s,p,0,f,back,1080,1080);
    int x=(s->w-SIDE_W)/2+58;
    panel(strip,FRONT_W+SIDE_W,s,x,0,SIDE_W);
    int ribs=0,arms=0,muscle=0,raised=0;
    for(int y=0;y<HEIGHT;y++)for(int j=0;j<SIDE_W;j++){
        int k=y*s->w+x+j;
        if(!s->depth[k])continue;
        if(s->ids[k]==RIBS+1)ribs++;
        if(s->ids[k]==ARM_MUSCLE+1)muscle++;
        if(s->ids[k]==ARM_BONES+1||s->ids[k]==ARM_MUSCLE+1){
            arms++;
            if(j>SIDE_W/2&&y<HEIGHT/3)raised++;
        }
    }
    // An idle skeleton breathing throughout the shot must not pass.
    if(f==PEAK&&raised<100)return FALSE;
    if((f==FIRST||f==LAST)&&raised)return FALSE;
    return ribs>100&&arms>100&&muscle>150;
}
static BOOL reachMovie(Surface *s,Project *p,U32 *strip){
    static Movie film;
    U32 hash[FRAMES];
    if(!openMovie(&film,movieFile,p,WIDTH,HEIGHT))return FALSE;
    for(int f=0;f<FRAMES;f++){
        if(!reachFrame(s,p,f,strip)||!appendMovie(&film,strip)){
            pauseMovie(&film);return FALSE;
        }
        hash[f]=digest(strip,WIDTH*HEIGHT*sizeof(U32));
    }
    if(!finishMovie(&film)||!checkMovie(movieFile,WIDTH,HEIGHT,p->fps,FRAMES))return FALSE;
    clearTextureCache();
    if(!loadProject(projectFile,p))return FALSE;
    const Beat *g=p->drama.beats;
    if(p->drama.count!=1||g->action!=GREET||g->first!=FIRST||g->last!=LAST)return FALSE;
    static const int probes[]={FRAMES-1,FIRST,PEAK,LAST,PEAK-18,PEAK+18,PEAK-6,PEAK+6,0};
    for(int j=0;j<COUNT(probes);j++){
        int f=probes[j];
        if(!reachFrame(s,p,f,strip)||hash[f]!=digest(strip,WIDTH*HEIGHT*sizeof(U32)))return FALSE;
    }
    return TRUE;
}
int reachTest(void){
    static Project project;
    static Surface surface;
    if(!reachProject(&project)){logLine(L"Cannot set up reach from ..\\Zhou-acting.ehp\r\n");return 1;}
    initSurface(&surface);
    U32 *strip=allocate(WIDTH*HEIGHT*sizeof(U32));
    BOOL ok=reachMovie(&surface,&project,strip);
    release(strip);
    logLine(ok?L"Zhou reach: 12 / 48 / 84, two film views, F2 bones, muscles and seek PASS\r\n":
        L"Zhou reach render, AVI or replay check FAILED\r\n");
    return !ok;
}
