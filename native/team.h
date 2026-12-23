#pragma once
#include "load.h"

// The facing performers take opposite rails. All dimensions in metres.
#define RAIL_Y .218f
#define RAIL_X .158f
#define RAIL_Z .173f
#define TEAM_STAND .716f
#define TEAM_ALIGNMENT 6.f
#define TEAM_START 3.95f
#define TEAM_FINISH 2.86f
#define REBALANCE 1.70f
#define STAND_UP_TIME 2.85f
enum { TEAM_NORMAL,TEAM_YIELD,TEAM_CAUTIOUS,TEAM_INDEPENDENT };
static inline BOOL teamAssisted(const TeamLift *t){
    int mask=t->crossing.knees;
    return (mask==1||mask==2)&&t->strategy!=TEAM_INDEPENDENT;
}
typedef struct {
    float travel,speed,pull,slide,impulse,step,dip;
} Carrier;
typedef struct {
    Carrier carrier[2];
    float box,speed;
    int lower,knees;
    float settled;
} Tandem;
typedef struct {
    float bottom,angle,force[2],support;
    float velocity,spin;
    Tandem motion;
} TeamState;
static inline BOOL sameFooting(const Crossing *a,const Crossing *b){
    return a->stride==b->stride&&a->lower==b->lower&&a->walk==b->walk&&a->knees==b->knees&&
        a->onset==b->onset&&a->speed==b->speed&&
        a->friction[0]==b->friction[0]&&a->friction[1]==b->friction[1]&&
        a->plant[0]==b->plant[0]&&a->plant[1]==b->plant[1];
}
static inline BOOL teamMember(const Beat *b,const Route *r,int id){
    return b&&r&&b->action==TEAM_LIFT&&(b->actor==id||r->team.peer==id);
}
static inline float beatPhase(const Beat *b,int frame){
    return clamp((float)(frame-b->first)/(b->last-b->first),0,1);
}
static inline Vec pitchPoint(Vec v,float a){
    float s=sine(a),c=cosine(a);
    return vec(v.x,c*v.y-s*v.z,s*v.y+c*v.z);
}
float teamDuration(const TeamLift *t,int fps);
int teamStrides(const TeamLift *t);
void teamFooting(const Project *p,const Beat *b,Route *r,BOOL protection);
float soleTraction(const Project *p,Pose stand,float side,float width);
void tandemStep(const TeamLift *t,TeamState *q,float time,float dt);
void tandemPose(const TeamLift *t,const Tandem *q,LoadPose *p,Vec path);
float tandemOffset(const TeamLift *t,const Tandem *q,float phase);
void protectionLoad(const TeamLift *t,const TeamState *state,LoadPose *p,Vec path);
TeamState teamSample(const TeamLift *t,float phase);
float teamProgress(const TeamLift *t,float phase);
Pose teamActor(const Beat *b,const Route *r,int id,float phase);
Vec teamCenter(const TeamLift *t,float progress);
Vec teamBase(const TeamLift *t,float phase);
LoadPose teamLoad(const Beat *b,const Route *r,int partner,float phase);
BOOL teamPossible(const TeamLift *t);
BOOL teamDynamicsTests(void);
BOOL planTeam(Project *p,int lead,int peerId,int cargoId,int frame,int strategy,WCHAR *error);
BOOL validTeam(const Project *p,int j);
BOOL teamWalk(const Project *p,int i,Pose goal,int frame,Beat *b,Route *r);
BOOL teamClear(const Project *p,int j);
