#pragma once
#include "mesh.h"

typedef struct {Vec posed,neutral;} FacePoint;
void conserveCheek(FacePoint *dst,const FacePoint *ring,const FacePoint *lo,
    const FacePoint *hi,int sides,const Features *f,const Expression *e,const FacialFrame *face);
float fatDepth(const FaceSide *side,Vec rest);
BOOL tissueTest(void);
void oralCavity(Rig *rig,const FacePoint *lower,const FacePoint *upper,int sides,BOOL close);
BOOL oralTest(void);
