#pragma once
#include "core.h"

// The palm touching the floor and the free hand reaching for a partner
// have independent goals. Forces are positive up, including the helper's
// opposite (downward) hand reaction.
typedef struct {
    int side,down,helper;
    float age,kneel,plant,join;
    float palmForce,kneeForce,shared,feet;
} Protection;

// All points in the actor's unscaled stance frame, in metres. The bottom
// of the prop is the common contact reference for both wrists and the desk.
typedef struct {
    int kind;
    float mass,phase,seconds,reach,grip,lift,effort,squat;
    Vec prop;
    float force,lean,twist,focus,compression;
    // Scene hauls use world metres for the hands and cargo. Runtime only.
    const Beat *haul;
    const Route *track;
    Vec reaction;
    float stance; // signed foot transfer, positive when supported on the right
    Vec footShift[2];
    float footTurn[2];
    float tilt,slip,gripBias,recoil;
    float pitch; // rotation about the local transverse rail
    float sway,brace,alarm; // lateral pelvis offset, torso roll, protective reflex
    int partner;
    Protection protect;
} LoadPose;
static inline BOOL sharedGrip(const LoadPose *p){return p->haul&&p->haul->action==TEAM_LIFT;}
LoadPose sampleLoad(int kind,float phase,float seconds);
LoadPose beatLoad(const Beat *b,int frame,int fps);
static inline BOOL liftingHand(const LoadPose *p,int side){
    return p->kind&&(side>0||p->kind==LIFT_CRATE);
}
