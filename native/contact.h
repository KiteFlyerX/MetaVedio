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
    float straighten;
    int legs,arms;
} PoseCorrection;
typedef struct {
    int self,pair,sweeps;
    float selfBefore,selfAfter,pairBefore,pairAfter;
} ContactReport;
typedef struct {
    PoseCorrection actor[OBJECTS];
    ContactReport report;
} ContactFrame;
ContactFrame *solveContacts(const Project *p,int frame);
