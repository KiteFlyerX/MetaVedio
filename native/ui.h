#pragma once
#include "study.h"
#include "cargo.h"
#include "team.h"
#include "brace.h"
#include "skid.h"
enum {
    INSPECT=520,STUDY_AREA,STUDY_OUT,STUDY_IN,STUDY_RESET,STUDY_BONES,
    STUDY_MUSCLE,STUDY_ORGANS,STUDY_ALL,STUDY_OPEN,STUDY_CLOSE,STUDY_NEXT,
    STUDY_FRONT,STUDY_SIDE,STUDY_REAR,STUDY_BACK,STUDY_FACE,STUDY_FOLLOW,STUDY_REST,
    STUDY_CHOOSE=560,STUDY_HIDE=600
};
enum {
    NEW_PROJECT=1,SAMPLE,OPEN,SAVE,SAVE_AS,UNDO,REDO,GUIDE,EXPORT,
    IMPORT,PUBLISH,FORK,DUPLICATE,REMOVE,SCROLL_UP,SCROLL_DOWN,
    TAB_ITEM,TAB_CAMERA,TAB_SHOT,CAM_A,CAM_B,AUTO_CAM,QUALITY,
    PLAY,PREV,NEXT,REWIND,END_FRAME,SEEK,
    COLOR,WALK,KEY_ADD,KEY_DELETE,INTERPOLATION,MODE,BIND,CUT,NIGHT,FOG,SEASON,FPS,
    STILL,VIDEO,SEQUENCE,STOP_JOB,VIEWPORT,PRESET_SAVE,PRESET_LOAD,SHOTS_MENU,SHOT_NEW,SHOT_COPY,EPISODE_NEW,SHOT_DELETE,SEGMENTS,SHARE,MOTION_SAVE,MOTION_LOAD,LIGHT_SAVE,LIGHT_LOAD,APPEARANCE,AI_CAST,SHOT_CONTINUE,
    LOCAL_CUP,LOCAL_BOTTLE,LOCAL_CRATE,CARRY_SET,LOCAL_HAUL,HANDLE_WET,LOCAL_WITNESS,SHOT_SELECT=70,
    LOCAL_SURPRISE=88,LOCAL_PREPARE,LOCAL_TEAM=90,LOCAL_YIELD,LOCAL_BRACE,LOCAL_RECOVER,LOCAL_SKID,LOCAL_ALONE,
    LOCAL_PUSH,LOCAL_PULL,LOCAL_HIT,LOCAL_EFFORT,ADD=100,DROP_MENU=110,DROP_FORWARD,DROP_BACKWARD,DROP_LATERAL,DROP_OTHER,DROP_ENDING,BALANCE_MENU,WALK_POINT,WALK_REDIRECT,WALK_EXTEND,CHOOSE=200,LESS=300,MORE=400
};
enum { POS_X,POS_Y,POS_Z,ANGLE,JOINT,SCALE_X,SCALE_Y,SCALE_Z,
    EYE_X,EYE_Y,EYE_Z,YAW,PITCH,FOV,OFF_X,OFF_Y,OFF_Z,SMOOTH,DURATION,LIGHT_YAW,CARGO_MASS };
typedef struct {RECT rect;int id;} Hit;
typedef struct {
    HWND window;
    Book book;
    Project project;
    Surface viewport;
    int w,h,frame,selected,first,tab,cam,quality,autoWidth;
    int playing,dirty,renderNeeded,hold,hover,drag;
    int mode,done,history,future,effort,dropMenu,holdDrop,walkPick;
    U64 started,refineAt;
    int startFrame;
    WCHAR path[MAX_PATH],notice[320],output[MAX_PATH];
    RECT area,track;
    Hit hits[180];
    int hitCount;
    HDC dc;
    HBITMAP canvas,previous;
    U32 *image;
    int canvasW,canvasH;
    HFONT regular,bold,small,mono,title;
    BOOL studying;
    Inspection body;
    int actor,turnX,turnY;
    U32 previousMask;
} Editor;
extern Editor app;
static inline int activeCam(void){return app.cam<0?app.frame>=app.project.cut:app.cam;}
static inline Object *selected(void){
    return app.selected<0||app.selected>=app.project.count?NULL:&app.project.obj[app.selected];
}
static inline BOOL carryProp(const Object *o){
    return o&&(o->type==WORKBENCH||o->type==CARGO);
}
static inline BOOL haulActor(const Project *p,const Object *o){
    if(o&&o->type==ACTOR)for(int i=0;i<p->drama.count;i++){
        const Beat *b=&p->drama.beats[i];
        if((b->actor==o->id&&b->action==HAUL)||skidPeer(b,p->routes+i,o->id))return TRUE;
        if(teamMember(b,p->routes+i,o->id))return TRUE;
    }
    return FALSE;
}
// Only independent extras can edit their underlying walking track while
// the last actor is walking. Leave all prior performances protected.
static inline BOOL crossingTrack(const Project *p,const Object *o,int frame){
    int n=p->drama.count;
    if(!n||!o||o->type!=ACTOR||seatAt(p,o->id,frame))return FALSE;
    const Beat *last=p->drama.beats+n-1;
    if(last->action!=WALK_TO||frame<last->first||frame>=last->last)return FALSE;
    for(int j=0;j<n;j++){
        const Beat *b=p->drama.beats+j;
        if(b->actor==o->id||teamMember(b,p->routes+j,o->id)||skidPeer(b,p->routes+j,o->id)||
           braceMember(b,o->id))return FALSE;
    }
    return TRUE;
}
BOOL catalogTest(void);
BOOL catalog(HWND owner,WCHAR *path);
BOOL assetDialog(HWND owner,const WCHAR *path,Asset *a,BOOL importing);
void paint(void);
void disposeUI(void);
int hitAt(int x,int y);
void dispatch(int id,int x,int y);
