#pragma once
#include "load.h"

// The facing performers take opposite rails. All dimensions in metres.
#define RAIL_Y .218f
#define RAIL_X .158f
#define RAIL_Z .173f
#define TEAM_STAND .716f
#define TEAM_ALIGNMENT 6.f
typedef struct {
    float bottom,angle,force[2],support;
    float velocity,spin;
} TeamState;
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
TeamState teamSample(const TeamLift *t,float phase);
float teamProgress(const TeamLift *t,float phase);
Pose teamActor(const Beat *b,const Route *r,int id,float phase);
Vec teamCenter(const TeamLift *t,float progress);
Vec teamBase(const TeamLift *t,float phase);
LoadPose teamLoad(const Beat *b,const Route *r,int partner,float phase);
BOOL teamPossible(const TeamLift *t);
BOOL teamDynamicsTests(void);
BOOL planTeam(Project *p,int lead,int peerId,int cargoId,int frame,BOOL challenge,WCHAR *error);
BOOL validTeam(const Project *p,int j);
BOOL teamWalk(const Project *p,int i,Pose goal,int frame,Beat *b,Route *r);
BOOL teamClear(const Project *p,int j);
