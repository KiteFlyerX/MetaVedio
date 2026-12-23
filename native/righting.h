#pragma once
#include "tumble.h"
typedef struct {
    DropSample start;
    Vec goal[D_COUNT],origin,right,front,mark;
    float yaw,distance,time,drive;
    int mode,lead;
} Righting;
BOOL directRise(Righting *r,const DropScene *s,DropSample *f,int elapsed);
