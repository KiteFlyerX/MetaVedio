#pragma once
#include "core.h"

enum { MAX_OBSERVATIONS=OBJECTS+3+CAFE_TABLES*2, REQUEST_CHARS=32768, RESPONSE_BYTES=65536, IMAGE_BYTES=12*1024*1024 };
typedef struct {
    WCHAR endpoint[512],model[96],token[512];
    BOOL explicitBase64;
} Provider;
typedef struct {
    int id;
    Vec position;
    float distance;
    const WCHAR *name;
    BOOL actor;
    BOOL seat,canSit;
    int occupant;
    float yaw,cushion;
} Target;
typedef struct {
    int index,frame,count,seated;
    Pose self;
    Target targets[MAX_OBSERVATIONS];
} Observation;
typedef struct {
    int action,target;
    WCHAR line[65],memory[128];
    Reaction reaction;
    int liftStrategy,via;
} Decision;
typedef struct {
    Project project;
    Provider provider;
    const Provider *channels;
    int current,task,photoView;
    BOOL open,fitted;
    int index,start,rounds;
    volatile LONG stop,completed,done;
    WCHAR error[160];
} Rehearsal;
typedef BOOL (*Completion)(Rehearsal *job,const WCHAR *request,WCHAR *response);
BOOL planStand(const Project *p,const Observation *s,Beat *b);
float stageHeading(Vec a,Vec b,float fallback);
BOOL planRoute(const Project *p,const Observation *s,const Target *target,Beat *beat,Route *route);
Pose routePose(const Beat *b,const Route *route,int frame,Object *body);
float walkProgress(const Beat *b,int frame);
Pose routeSample(const Beat *b,const Route *r,float walk,float time,Object *body);
BOOL canObserve(const Project *p,int frame,Vec a,Vec b);
BOOL sawAction(const Project *p,int observer,const Beat *b,Vec listener);
Pose beatEnd(const Project *p,const Beat *b);
BOOL respondToDrop(Project *p,int index);
// Replies expand to ordinary beats and are never saved as action IDs.
enum { SPOT=ACTIONS, STAND_CLEAR };
int availableSpotter(const Project *p,const Observation *s,int cargo);
BOOL spotRequest(const Project *p,const Observation *s,const Target *actor);
int teamInvitation(const Project *p,const Observation *s,int cargo);
BOOL balanceSignal(const Project *p,const Observation *s,const Target *actor);
void observeScene(const Project *p,int index,int frame,Observation *s);
BOOL planBeat(Project *p,const Observation *s,const Decision *d);
BOOL makeRequest(const Project *p,const Observation *s,const WCHAR *model,WCHAR *result);
BOOL readDecision(const WCHAR *response,Decision *d);
BOOL validProvider(const Provider *config);
BOOL requestCompletion(Rehearsal *job,const WCHAR *request,WCHAR *response);
BOOL rehearse(Rehearsal *job,Completion complete);
enum { T_REHEARSE,T_DESIGN,T_PHOTO };
BOOL readTint(const WCHAR *s,U32 *color);
BOOL designRole(Rehearsal *job,Completion complete);
BOOL generatePhoto(Rehearsal *job,Completion complete);
BOOL decodePortrait(const U8 *png,int bytes,U32 *pixels);
BOOL decodeTexture(const U8 *png,int bytes,U32 *pixels,int resolution);
BOOL fitPhoto(Project *project,int index);
int auditionTest(Surface *s);
BOOL castControlTest(HWND owner);
BOOL castDialog(HWND owner,Project *p,int index,int *frame);
