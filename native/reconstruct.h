#pragma once
#include "core.h"

// Shared coordinates for the frontal, oblique and profile observations.
// The sampled head already satisfies the sagittal constraints. Its two
// lateral radii and its off-axis relief remain free to move.
enum { FIT_ROWS=61, FIT_ARC=32 };
// Coordinates are fractional radius (-1..1) and eye-to-chin height.
enum { RELIEF_HALF=48, RELIEF_W=2*RELIEF_HALF+1, RELIEF_H=109, RELIEF_EYE=33, RELIEF_SCALE=75 };
typedef struct {
    Vec delta[FIT_ROWS]; // local mm: photo left, photo right, cheek depth
    float relief[RELIEF_H][RELIEF_W]; // signed depth corrections in mm
    int matched[2];
    int rows[VIEW_TOTAL],yaw;
    float cs,sn,scale,u,v,eyeDepth,width,tilt;
    // Vertical registration in analysis texels, shared by fitting and shading.
    float shift[2][RELIEF_H];
} FaceSurface;
struct Makeup;
typedef void (*HeadSection)(void *context,float t,Vec *arc);
// Sample the actual neutral surface after the contour solve. X and Y
// are in mm. Z stores d(depth)/d(relief) at this sample.
typedef void (*HeadGrid)(void *context,const FaceSurface *fit,float t,Vec *samples);
const FaceSurface *reconstruct(const struct Makeup *m,const Shape *shape,HeadSection sampleRow,
                               HeadGrid sampleGrid,void *context);
void clearFaceCache(void);
Vec surfaceAdjustment(const FaceSurface *fit,float t);
void fitRelief(FaceSurface *fit,const struct Makeup *m,HeadGrid sampleGrid,void *context);
float depthCorrection(const FaceSurface *fit,float fraction,float height);
float registrationShift(const FaceSurface *fit,int view,float height);
void obliqueUV(const FaceSurface *fit,float length,float x,float depth,float height,float *u,float *v);
void frontUV(const struct Makeup *m,float x,float z,float *u,float *v);
BOOL reliefTest(void);
