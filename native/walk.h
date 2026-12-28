#pragma once
#include "forward.h"

typedef struct {
    BalanceFrame body;
    Pose root; // simulated mark relative to start, metres and degrees
    float yaw[2],friction,travel;
} WalkFrame;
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
BOOL settledWalk(const WalkPlan *p);
const WalkFrame *walkAt(const WalkPlan *p,int frame);
BOOL walkTests(void);
