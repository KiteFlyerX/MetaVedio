#pragma once
#include "anatomy.h"

#include "fibre.h"
float recruitment(const LoadPose *p,int region,float side);
void poseFibres(FibreField *field,const Rig *r,const Object *o,const BodyMotion *motion,int frame,int fps,float width,float height);
float fibreStation(float drive,float t);
void balanceVolume(const Vec *rest,const Vec *posed,const float *profile,float *radius,int count);

// Low resolution material coordinates. X runs around a closed panel,
// Y descends from the shoulder or hip. Values are in local metres.
enum { PANEL_X=8, PANEL_Y=13 };
typedef struct {
    float skin,slide;        // radial and axial displacement under the garment
    float gap,carry,skew;    // clearance, axial slip and circumferential slip
} Swatch;
typedef struct Fabric {
    Swatch grid[PANEL_Y][PANEL_X];
    Vec hip[2],thigh[2];
    float squat,lean;
} Fabric;
void solveFabric(Fabric *out,const LoadPose *p,int region,float side);
Swatch clothAt(const Fabric *panel,float c,float d,float t);
Vec coatMotion(const Fabric *panel,float c,float d,float z,float width);
Vec clearThighs(const Fabric *panel,Vec point,float d,float width);
int softTests(void);
