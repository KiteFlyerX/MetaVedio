#pragma once
#include "core.h"

// Shared coordinates for the frontal, oblique and profile observations.
// The sampled head already satisfies the sagittal constraints. Its two
// lateral radii and its off-axis relief remain free to move.
enum { FIT_ROWS=41, FIT_ARC=20 };
// Coordinates are fractional radius (-1..1) and eye-to-chin height.
enum { RELIEF_HALF=32, RELIEF_W=2*RELIEF_HALF+1, RELIEF_H=73, RELIEF_EYE=22, RELIEF_SCALE=50 };
typedef struct {
    Vec delta[FIT_ROWS]; // local mm: photo left, photo right, cheek depth
    float relief[RELIEF_H][RELIEF_W]; // signed depth corrections in mm
    int matched[2];
    int rows[VIEW_TOTAL],yaw;
    float cs,sn,scale,u,v,eyeDepth,width;
} FaceSurface;
struct Makeup;
typedef void (*HeadSection)(void *context,float t,Vec *arc);
const FaceSurface *reconstruct(const struct Makeup *m,const Shape *shape,HeadSection sampleRow,void *context);
void clearFaceCache(void);
Vec surfaceAdjustment(const FaceSurface *fit,float t);
void fitRelief(FaceSurface *fit,const struct Makeup *m,HeadSection sampleRow,void *context);
float depthCorrection(const FaceSurface *fit,float fraction,float height);
void frontUV(const struct Makeup *m,float x,float z,float *u,float *v);
BOOL reliefTest(void);
