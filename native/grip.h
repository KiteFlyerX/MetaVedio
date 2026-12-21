#pragma once
#include "mesh.h"

// In the actor's stance frame before scaling, lean or shoulder rotation.
Vec loadWrist(const LoadPose *p,int side);
void loadHand(Rig *base,int side,Vec wrist,Vec elbow,int bones,U32 skin);
void loadProps(Rig *base);
void sceneProp(Rig *r,int type);
int gripTests(void);
