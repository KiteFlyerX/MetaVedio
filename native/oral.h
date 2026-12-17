#pragma once
#include "mesh.h"

typedef struct {Vec posed,neutral;} FacePoint;
void oralCavity(Rig *rig,const FacePoint *lower,const FacePoint *upper,int sides,BOOL close);
BOOL oralTest(void);
