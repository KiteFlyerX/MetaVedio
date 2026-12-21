#pragma once
#include "core.h"

// Symmetric cross-section extruded along Y. Translation is 3D, rotation
// is constrained to the axis perpendicular to the tipping plane.
typedef struct {
    const Vec *rim;
    int count;
    float mass,inertia,friction,restitution;
} Solid;
typedef struct {
    Vec center,velocity;
    float tilt,spin,normalImpulse;
    int sleeping;
    int contactMade;
} BodyState;

static inline Vec tip(Vec v,float angle){
    float c=cosine(angle),s=sine(angle);
    return vec(c*v.x+s*v.z,v.y,c*v.z-s*v.x);
}
void advanceSolid(BodyState *b,const Solid *shape,float floorZ,float dt);
float solidBottom(const BodyState *b,const Solid *shape);
BOOL rigidTests(void);
