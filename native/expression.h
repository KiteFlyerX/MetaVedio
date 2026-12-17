#pragma once
#include "core.h"

// Evaluated at the requested frame, never accumulated between frames.
// Gaze is the iris displacement in local head millimetres, +Z up.
typedef struct {
    float frontalis,corrugator,orbital,zygomatic,levator,risorius,depressor;
    float cheek,lipRing;
} Muscles;
typedef struct {
    float jaw,round,spread;
    float smile,brow,inner,squint,asymmetry;
    float gazeX,gazeZ;
    float focusMeters,yaw;
    float pitch,roll,press,flare;
    float jawSin,jawCos,tongueUp,tongueFront,mentalis,purse;
    float cheekLoad,lipLead;
    float swallow,inhalation,avert,lidDrop;
    Muscles muscle[2];
} Expression;
Vec jawPoint(const Expression *e,Vec rest);
float microAct(Expression *e,const Project *p,int index,int frame,Pose pose,const Beat *beat,U32 seed);
BOOL responseTest(Project *p);
BOOL muscleTest(void);
float blinkAperture(float seconds,U32 identity,int longHair);
float focusYaw(const Project *p,int index,int frame,Pose pose);
Expression expressionAt(const Project *p,int index,int frame,Pose pose,const Beat *beat);
Vec expressPoint(const Expression *e,Vec rest,float rowZ,BOOL lower,const Features *f,
    float eyeCenter,float opening);
