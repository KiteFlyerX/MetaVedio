#pragma once
#include "core.h"

// Endpoints are world-space metres. A zero-length segment is a sphere.
typedef struct { Vec a,b; float radius; } Capsule;
typedef struct { Vec normal; float u,v,depth,time; } Touch;
BOOL closestContact(Capsule a,Capsule b,Touch *hit);
BOOL sweptContact(Capsule fromA,Capsule a,Capsule fromB,Capsule b,Touch *hit);
BOOL contactGeometryTests(void);
