#pragma once
#include "forward.h"

typedef struct {
    BalanceFrame body;
    Pose root; // simulated mark relative to start, metres and degrees
    float yaw[2],friction,travel;
    float lookTurn,watchGround; // relative radians and attention weight
    float pad[2][4]; // normal forces (N) under heel, both metatarsals and toe
    Synergy pool[2];
    float fatigue[2],captureError; // muscle capacity loss and forecast error in metres
    Vec correction; // limited additional horizontal acceleration, m/s^2
    Vec placement; // swing-foot correction retained until the next lift, m
    float bearing[2],slipRisk[2],startle; // delayed afferents and protective response
    TissueInertia lag;
    GarmentInertia garment;
} WalkFrame;
// The fixed foot mark is an unrolled reference. Offset the visible sole
// so that the contacting edge stays fixed through the roll.
static inline Vec rollOffset(float pitch,float yaw,float w,float h){
    float edge=(pitch>0?-.069f:.201f)*w;
    return turn(vec(0,edge*(1-cosine(pitch)),-edge*sine(pitch)*h),yaw);
}
static inline float walkWidth(const WalkPlan *p){
    return p->build?.96f*(p->build*.01f):(p->appearance?.91f:1);
}
static inline float walkHeight(const WalkPlan *p){
    return p->height?p->height/180.f:(p->appearance?.949f:1);
}
static inline Vec walkFoot(int k,float width){return mul(vec(.105f*width,.045f,0),k?1.f:-1.f);}
static inline Vec landingPoint(Landing a){return vec(a.x*.001f,a.y*.001f,a.z*.001f);}
static inline float walkAngle(float degrees){
    while(degrees>180)degrees-=360;
    while(degrees< -180)degrees+=360;
    return degrees;
}
int walkTicks(const WalkPlan *p);
int committedSteps(const WalkPlan *p,int frame);
int walkStepStart(const WalkPlan *p,int step);
static inline int firstPause(const WalkPlan *p){
    for(int i=0;i<p->count;i++)if(p->pause[i])return i;
    return -1;
}
BOOL redirectWalk(Project *p,int index,int frame,Vec destination,int target);
BOOL extendWalk(Project *p,int index,int frame,Vec destination,int target);
BOOL adaptWalk(Project *p,int frame);
BOOL disturbWalk(Project *p,int index,int frame,int direction,int level);
// A push can end a walk early. The original contact plan is retained
// so its preview, including the last attempted step, can be replayed.
int lossFrame(const WalkPlan *plan);
BOOL pushWalkingActor(Project *p,int index,int frame,int direction,int level,BOOL rise);
BOOL settledWalk(const WalkPlan *p);
const WalkFrame *walkAt(const WalkPlan *p,int frame);
const WalkFrame *walkSamples(const WalkPlan *p);
Pose walkMark(const Beat *b,const WalkPlan *p,int frame);
BOOL walkPath(const Project *p,int index,const Beat *b,Route *route,BOOL avoidLow);
BOOL walkHarbour(const Object *street,const Beat *b,const WalkPlan *plan);
BOOL walkClear(const Project *p,int j);
BOOL planWalk(Project *p,int index,int first,Vec destination,int target);
BOOL walkRecord(const Project *p,int j,int index);
BOOL walkTests(void);
