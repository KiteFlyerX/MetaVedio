#pragma once
#include "motion.h"
#include "fibre.h"

enum { BALANCE_HZ=240, BALANCE_SECONDS=4, BALANCE_TICKS=BALANCE_SECONDS*BALANCE_HZ };
// Local metres and seconds. Only the direction and effort go in a take.
// Muscles and pressure are sampled at the same tick as the moving body.
typedef struct {
    Vec com,velocity,force,push,pressure,spin,torque;
    Vec foot[2],trunk,hip,head,arm[2],elbow[2];
    float mass,load[2],lift[2],response,drive[2];
    int steps;
    FibreField field;
} BalanceFrame;
const BalanceFrame *balanceFrame(int direction,int level,float width,float height,int tick);
BOOL forwardTests(void);
