#pragma once
#include "motion.h"
#include "fibre.h"

enum { BALANCE_HZ=240, BALANCE_SECONDS=4, BALANCE_TICKS=BALANCE_SECONDS*BALANCE_HZ };
// Local metres and seconds. Only the direction and effort go in a take.
// Muscles and pressure are sampled at the same tick as the moving body.
typedef struct {
    Vec com,velocity,force,push,pressure,spin,torque;
    Vec foot[2],trunk,hip,head,arm[2],elbow[2],recruit[2];
    Vec lumbar,blade[2];
    float mass,load[2],lift[2],pitch[2],response;
    int steps;
    FibreField field;
} BalanceFrame;
const BalanceFrame *balanceFrame(int direction,int level,float width,float height,int tick);
const BalanceFrame *balanceAt(const Beat *beat,const Route *route,int frame,int fps,float width,float height);
BOOL planBalance(Project *p,int index,int first,int direction,int level);
BOOL balanceClear(const Project *p,int beat);
BOOL forwardTests(void);
