#pragma once
#include "core.h"
#include "cranial.h"

// Evaluated at the requested frame, never accumulated between frames.
// Gaze is the iris displacement in local head millimetres, +Z up.
typedef struct {
    float frontalis,corrugator,orbital,zygomatic,levator,risorius,depressor;
    float cheek,lipRing;
} Muscles;
// In the head's neutral frame, in mm. The two sides are measured
// independently. Insertion points move with the skin, origins with bone.
enum { SMILE_LINE, WIDEN_LINE, LOWER_LINE, LIFT_LINE, ALAR_LINE, FACE_LINES };
typedef struct {
    Vec origin,insertion,axis;
    float length,travel,radius;
    float pull; // Tension divided by insertion stiffness, in mm.
} FaceLine;
typedef struct {
    Vec orbit,malar,angle,temple;
    Vec highPad,lowPad;
    float highDepth,lowDepth;
    // Per-pose transport in the fitted head frame, in millimetres.
    Vec highFlow,lowFlow,drift;
    Vec padNormal;
    float compression;
    FaceLine line[FACE_LINES];
} FaceSide;
typedef struct {
    Vec hinge,chin,lip,nasal;
    FaceSide side[2];
    Cranium bone;
} FacialFrame;
typedef struct {
    float jaw,round,spread;
    float smile,brow,inner,squint,asymmetry;
    float gazeX,gazeZ;
    float focusMeters,yaw;
    float pitch,roll,press,flare;
    float jawSin,jawCos,tongueUp,tongueFront,mentalis,purse;
    float tipSeal,dorsalSeal,dentalCurl; // Independent speech contacts, 0..1.
    float cheekLoad,lipLead;
    float swallow,inhalation,avert,lidDrop;
    float breathOffset,pulseOffset,exertion,finger[2],restTurn,startle;
    Vec cheekLag;
    float lead;
    Muscles muscle[2];
    Vec hinge;
    Vec upperRecoil,lowerRecoil; // residual relative to the fitted pose, mm
    float lidLag;
} Expression;
Vec jawPoint(const Expression *e,Vec rest);
void resolveExpression(Expression *e);
float microAct(Expression *e,const Project *p,int index,int frame,Pose pose,const Beat *beat,U32 seed);
BOOL responseTest(Project *p);
BOOL muscleTest(void);
float blinkAperture(float seconds,U32 identity,int longHair);
float focusYaw(const Project *p,int index,int frame,Pose pose);
Expression expressionAt(const Project *p,int index,int frame,Pose pose,const Beat *beat);
Vec expressPoint(const Expression *e,const FacialFrame *face,Vec rest,float rowZ,BOOL lower,const Features *f,
    float eyeCenter,float opening);
void attachLines(FaceSide *side,Vec corner,Vec lip,Vec maxilla,const Expression *e);
Vec musclePull(const FaceSide *side,Vec rest);
Vec movePad(const FacialFrame *face,Vec q,const Features *f,const Expression *e);
