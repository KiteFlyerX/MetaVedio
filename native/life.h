#pragma once
#include "motion.h"
#include "expression.h"

// State on the shot clock. Respiratory phase in radians, cardiac
// phase in cycles, ground-plane displacement in metres.
typedef struct {
    float breath,beat,work,alert,swallow,quiet;
    float finger[2],sigh,restTurn;
    float shift,pressure,rate;
    float flinch,bracing,pant;
    Vec neck;
    float heading;
    BOOL falling,held;
    Vec neckShift;
    float nod;
} LifeSample;
const LifeSample *lifeTrack(const Project *p,int actor);
void lifeFace(Expression *e,const LifeSample *life);
void lifeStance(BodyMotion *m,const LifeSample *life,float width,float seat);
