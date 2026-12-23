#pragma once
#include "core.h"

// One actor-local frame per side. The socket excursion is in metres,
// rotation in radians. The other controls are dimensionless.
typedef struct {
    Vec socket;
    float activation,rotation,protraction,flexion,compression,lag,width;
    float indent,skinDepth,shear,station,palm;
    float flexor,extensor,forearm;
    BOOL rear;
} Shoulder;
Shoulder shoulderAt(Vec base,float width,float side,float arm,float bend,float velocity);
Vec scapulaPoint(const Shoulder *joint,float side,Vec rest);
float deltoidScale(const Shoulder *joint,float t,float anterior);
Vec neckStretch(const Shoulder *joint,float side,float lateral,float z);
float reachAt(const Beat *beat,float frame);
BOOL shoulderTestCases(void);
BOOL sleeveTestCases(void);
BOOL jacketTestCases(void);
