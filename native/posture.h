#pragma once
#include "forward.h"
#include "dynamics.h"

// Shared by reactive stance and purposeful walking. Values are in a fixed
// frame at the actor's starting mark, with right, forward and up axes.
typedef struct {Vec offset,speed,tilt,spin;} Sense;
typedef struct {
    LinkSystem body;
    Sense delay[REFLEX_TICKS];
    Vec position,speed,foot[2],mark,from,to,ankle,swingVelocity;
    Vec blade[2],bladeRate[2];
    float mass,activity,flight,settle,interval,impact;
    int steps,moving,closing,landed;
} Posture;
void standing(Posture *s,float width,float height);
void personalize(Posture *s,Physique a);
void integratePosture(Posture *s,BalanceFrame *f,const StanceDrive *drive,Vec push);
