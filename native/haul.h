#pragma once
#include "core.h"

// Plan once on the level floor. A failed plan leaves the recorded route intact.
BOOL haulRoute(const Project *p,int actorIndex,int cargoId,int frame,Beat *b,Route *route);
// Recheck the recorded path only after validating the object tracks and all beats.
BOOL haulClear(const Project *p,int actorIndex,const Beat *b,const Route *route);
float haulLength(const Beat *b,const Route *route);
// u is the eased fraction of the full journey, with the actor facing +Y locally.
Pose haulPath(const Beat *b,const Route *route,float u);
int haulRouteTests(void);
