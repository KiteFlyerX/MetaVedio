#pragma once
#include "motion.h"

// Positions in metres along the line joining the two standing actors.
// Positive travel is toward the helper. The hand pair shares one resultant.
typedef struct {
    float travel,back,drop,velocity,recoil,down;
    float normal,friction,reach,indent,first,step[2],time;
} BraceState;
#define BRACE_GAP .79f
#define BRACE_SECONDS 4
BraceState braceAt(const Brace *pair,float seconds);
void bracePosture(BodyMotion *body,const BraceState *s,int helper);
BOOL braceDynamicsTests(void);
