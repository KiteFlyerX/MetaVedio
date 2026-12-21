#pragma once
#include "load.h"
#include "rigid.h"

// HAUL has no seat. Reuse its route's cushion scalar for the recorded
// wet grip outcome: zero for no slip, one for a catch, one plus the time
// of the break for a drop. Validate by replaying the grip test on load.
static inline BOOL dropped(const Route *r){return r->cushion>1;}
static inline float pauseLength(const Route *r){return r->cushion==1?1.7f:0;}
static inline float testStart(const Route *r){
    return dropped(r)?r->carry.seconds-3.6f:(r->carry.seconds-pauseLength(r))*.5f;
}
static inline float slipAge(const Route *r,float phase){
    return phase*r->carry.seconds-testStart(r);
}
static inline float looseAge(const Route *r,float phase){
    return dropped(r)?slipAge(r,phase)-(r->cushion-1):-1;
}
typedef struct {
    float tilt,spin,press,right,release,peak,alpha;
} GripTest;
GripTest testHold(const Route *r,float seconds);
float gripResult(const Route *r,BOOL wet);
BodyState tumble(const Route *r,float freeSeconds);
BOOL landingSpan(const Route *r,float *minimum,float *maximum);
Vec crateBase(const BodyState *state);
float bottomGap(const Route *r,const BodyState *state);
float crateTilt(const Project *p,int id,int frame);
void stumble(LoadPose *load);
BOOL slipTests(void);
