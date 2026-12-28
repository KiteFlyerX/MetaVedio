#pragma once
#include "soft.h"

// Transient state for one reconstruction of the bounded pose history.
// The reference pose accounts for gravity and prescribed path travel.
typedef struct {float position,speed;} Response;
typedef struct {
    Response joint[2][FLEX_AXES],root[3];
    float guide[2][FLEX_AXES],offset[2][FLEX_AXES];
    BOOL ready;
} ActiveState;
void drivePose(ActiveState *state,BodyMotion *motion,FibreField *field,
    const MusclePair tone[2][4],const ArmAngles arm[2],float wave,float seat,
    float height,float width,Physique traits,float dt);
BOOL activeTests(void);
