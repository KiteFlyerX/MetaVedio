#pragma once
#include "load.h"

BOOL addCarrySet(Project *p,int actorIndex,int frame);
BOOL canHaul(const Project *p,int actorIndex,int frame,int cargoId);
BOOL benchOccupied(const Project *p,Vec bench,int frame);
BOOL planHaul(Project *p,int actorIndex,int frame,int cargoId,int benchId,WCHAR *error);
BOOL usesCargo(const Project *p,int id);
BOOL validHaul(const Project *p,int j);
Pose placedCargo(const Project *p,const Object *o,int frame);
Pose carrierAt(const Beat *b,const Route *r,float phase);
float haulProgress(const Route *r,float phase);
int haulSteps(const Beat *b,const Route *r);
LoadPose haulLoad(const Beat *b,const Route *r,float phase);
LoadPose actionLoad(const Beat *b,const Route *r,int frame,int fps);
