#pragma once
#include "soft.h"

// Pattern coordinates shared by the distant costume and the connected
// surface. The coat follows the spine, sleeves follow the solved arm
// sockets, and legs stay in the stance frame with the planted shoes.
typedef struct {float t,width,depth,front;} CoatCut;
typedef struct {
    Rig *trunk,*stance;
    const BodyMotion *motion;
    const Anatomy *body;
    const CoatCut *profile;
    int count;
    float width;
    ArmJoints arm[2];
} BodyFit;
typedef struct {Vec centre,x,y,axis;float w,d;} TrouserRing;
Vec fittedPoint(const BodyFit *fit,Vec p);
Vec coatVertex(const Anatomy *body,CoatCut cut,float width,float angle);
Vec trouserVertex(const Rig *r,const Fabric *panel,const FibreBand *band,const LegPose *leg,
    const TrouserRing *ring,int lower,float t,float c,float s,float width);
void sleeveRings(const BodyFit *fit,int side,const float *cuts,int count,Vec *out,int sides);
void fittedBody(const BodyFit *fit,U32 coat,U32 trim,U32 trousers);
