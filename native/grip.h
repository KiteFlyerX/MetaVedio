#pragma once
#include "mesh.h"

// In the actor's stance frame before scaling, lean or shoulder rotation.
Vec loadWrist(const LoadPose *p,int side);
void loadHand(Rig *base,int side,Vec wrist,Vec elbow,int bones,U32 skin);
void braceDigit(Rig *r,int finger,Vec axis,Vec radial,Vec inward,Vec rootJoint,Vec p,Vec q,Vec tip,U32 skin,float compression);
void loadProps(Rig *base);
void sceneProp(Rig *r,int type);
// Render and resolve a 960 x 540 load study with four samples per pixel.
void loadFilmFrame(Surface *s,const Project *p,int frame,int lens);
int gripTests(void);
BOOL teamContact(const LoadPose *load,int side,Vec wrist,Vec elbow);
