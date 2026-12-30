#pragma once
#include "core.h"

// Millimetres in the neutral head frame. Paired measurements remain
// independent except for the shared transverse mandibular hinge.
typedef struct {
    Vec medial,lateral,roof,floor;
    Vec maxilla,arch,body;
    Vec centre,axis;
    float thickness,length,bulge;
} CranialSide;
typedef struct {
    CranialSide side[2];
    float breadth,depth,confidence;
} Cranium;
Vec orbitalRim(const CranialSide *s,float u,float v);
BOOL craniumTest(void);
