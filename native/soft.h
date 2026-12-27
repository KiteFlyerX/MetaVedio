#pragma once
#include "anatomy.h"

#include "fibre.h"
float recruitment(const LoadPose *p,int region,float side);
typedef struct {float upper,fore;} ArmAngles;
ArmAngles swingAngles(const BodyMotion *motion,float side,float control,float gesture,float lagged,float seat,float lean);
void swingBones(ArmAngles a,float side,float width,float gesture,float lap,float flare,float time,Vec *upper,Vec *fore);
enum { POSE_SAMPLES=10 };
typedef struct {
    Vec hip[2],knee[2],ankle[2],chest;
    Vec shoulder[2],elbow[2],wrist[2];
    MusclePair tone[2][4];
    float bend[2],elbowBend[2],lean,twist;
} PoseSample;
typedef struct {PoseSample sample[POSE_SAMPLES];float dt;} PoseTrace;
void correctMotion(BodyMotion *motion,const PoseCorrection *fix);
void poseFibres(FibreField *field,PoseTrace *trace,const Rig *r,const Object *o,Pose pose,BodyMotion *motion,
    int frame,int fps,float width,float height);
float fibreStation(float drive,float t);
void balanceVolume(const Vec *rest,const Vec *posed,const float *profile,float *radius,int count);

// Low resolution material coordinates. X runs around a closed panel,
// Y descends from the shoulder or hip. Values are in local metres.
enum { PANEL_X=8, PANEL_Y=13 };
typedef struct {
    float skin,slide;        // radial and axial displacement under the garment
    float gap,carry,skew;    // clearance, axial slip and circumferential slip
    float pressure,traction; // contact corrections, in metres
} Swatch;
enum { SKIN_STEP=3, SKIN_COLS=PANEL_X*SKIN_STEP, SKIN_ROWS=(PANEL_Y-1)*SKIN_STEP+1 };
typedef struct Fabric {
    Swatch grid[PANEL_Y][PANEL_X];
    // Resolved volume displacement in the panel frame. Store samples,
    // never pointers into another actor's transient tetrahedral solve.
    Vec transport[SKIN_ROWS][SKIN_COLS];
    Vec hip[2],thigh[2];
    float squat,lean;
} Fabric;
void solveFabric(Fabric *out,const LoadPose *p,int region,float side);
enum { JACKET_PANEL, ARM_PANEL, LEG_PANEL=ARM_PANEL+2, GARMENT_PANELS=LEG_PANEL+2 };
void solveOutfit(Fabric *out,const LoadPose *p,const FibreField *field,float width,float height);
void poseOutfit(Fabric *out,const PoseTrace *trace,const FibreField *field,float width,float height,float fold);
Swatch clothAt(const Fabric *panel,float c,float d,float t);
Vec coatMotion(const Fabric *panel,float c,float d,float z,float width);
Vec clearThighs(const Fabric *panel,Vec point,float d,float width);
int softTests(void);
