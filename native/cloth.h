#pragma once
#include "core.h"

// Common dimensions for both the moving-frame panels and the full-body
// fall mesh. Depth is from the skin to the outside of the fabric, in m.
enum { LINED_COAT, SHIRT_SLEEVE, PANT_LEG, FOLDED_EDGE };
static inline float clothDepth(int material,float indent){
    float loft=material==FOLDED_EDGE?.002f:material==LINED_COAT?.00215f:
        material==SHIRT_SLEEVE?.0018f:.0013f;
    return loft*(1-.34f*clamp(indent*420,0,1));
}
// Smooth transition from static to sliding friction at 0.15 m/s.
static inline float clothGrip(float speed2){
    return 1-.43f*(speed2/(speed2+.0225f));
}
