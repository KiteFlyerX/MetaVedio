#pragma once
#include "response.h"

// Absolute rotations about the stage vertical, in radians. Keeping the
// individual angular momenta makes each internal reaction a signed pair.
enum { HIP_RING, LUMBAR, THORAX, SHOULDER_L, ELBOW_L=SHOULDER_L+2,
    WRIST_L=ELBOW_L+2, FEMUR_L=WRIST_L+2, TIBIA_L=FEMUR_L+2, ROTORS=TIBIA_L+2 };
typedef struct {
    float angle[ROTORS],momentum[ROTORS],inverse[ROTORS];
    float applied,ground,ankle[2],scale;
} LinkSystem;
void setupLinks(LinkSystem *s,float width,float height);
void applyMoment(LinkSystem *s,int part,float angularImpulse);
void turnLinks(LinkSystem *s,float leftSupport,float rightSupport,float dt);
float totalSpin(const LinkSystem *s);

enum { THUMB_PAD,INDEX_PAD,MIDDLE_PAD,RING_PAD,LITTLE_PAD,PALM_PAD,PATCHES };
typedef struct {
    PadState surface;
    float pressure,shear,traction,compression;
} FingerPad;
typedef struct {
    FingerPad pad[PATCHES];
    float normal,shear,traction,offset,dragOffset,closure;
} HandLoad;
// Clearances and normal compression in metres. Each pad has a separate
// travel limit, friction cone and elastic shear history. Index 5 = heel.
void grasp(HandLoad *h,float desired,float tilt,float travel,float mu,float pull,float dt);
BOOL dynamicsTests(void);
