#pragma once
#include "core.h"

// Six degrees of freedom in the local frame of the transfer aisle.
// Columns of the attitude matrix carry material axes into that frame.
typedef struct {
    Vec center,velocity,spin,x,y,z;
    float impact;
    int hit,rest;
} Flight;
Vec flightPoint(const Flight *q,Vec offset);
float flightGap(const Flight *q);
float flightRear(const Flight *q);
float flightYaw(const Flight *q);
void advanceFlight(Flight *q,float mass,float dt);
BOOL flightTests(void);
