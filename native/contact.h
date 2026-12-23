#pragma once
#include "core.h"

// Endpoints are world-space metres. A zero-length segment is a sphere.
typedef struct { Vec a,b; float radius; } Capsule;
typedef struct { Vec normal; float u,v,depth,time; } Touch;
BOOL closestContact(Capsule a,Capsule b,Touch *hit);
BOOL sweptContact(Capsule fromA,Capsule a,Capsule fromB,Capsule b,Touch *hit);
BOOL contactGeometryTests(void);

// Temporary adjustments in unscaled actor floor coordinates. No history
// is written to a beat, the undo stack or the project file.
typedef struct {
    Vec shift,knee[2],elbow[2],wrist[2];
    float straighten,yaw,pitch,roll;
    int legs,arms;
} PoseCorrection;
typedef struct {
    int self,pair,sweeps;
    float selfBefore,selfAfter,pairBefore,pairAfter;
} ContactReport;
// A small set of resolved world-space patches used only while building
// the visible surface. A reaction is measured in N s, not a displacement.
enum { PRESSURE_SITES=4 };
typedef struct {Vec centre,inward,shear;float depth,radius;} PressureSite;
typedef struct {
    Vec impulse,angularImpulse; // about the actor's floor mark, N m s
    PressureSite site[PRESSURE_SITES];
    int count;
} PressureField;
void compressSurface(const PressureField *field,Vec *point,Vec *normal);
typedef struct {
    PoseCorrection actor[OBJECTS];
    PressureField pressure[OBJECTS];
    ContactReport report;
} ContactFrame;
ContactFrame *solveContacts(const Project *p,int frame);
