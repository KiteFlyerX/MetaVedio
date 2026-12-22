#pragma once
#include "core.h"

// One material contact, in SI units. Positive travel is along the local
// tangent of the first surface relative to the second. Only irreversible
// slip moves the material landmark under the fingers.
typedef struct {
    float skin,deep,palm;
    float shear,slip,distance,work;
    int sliding;
} PadState;
float pressPad(PadState *pad,float normal,float travel,float dt,float friction);
float contactImpulse(float speed,float effectiveMass,float depth,float dt);
BOOL responseTests(void);
// Tip and knuckle anchors must approach the cloth by the same amount as
// the transverse finger section flattens under the measured palm load.
static inline float digitThickness(float palm){
    return 1-.18f*clamp(palm/.003f,0,1);
}
