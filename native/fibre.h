#pragma once
#include "core.h"

// Local frame of each segment. XY is a transverse shift in metres,
// Z the peak excursion towards its tendon, and twist is in radians.
enum { SOFT_UPPER, SOFT_FOREARM, SOFT_THIGH, SOFT_CALF, SOFT_COAT, SOFT_TRAP, FIBRE_REGIONS };
typedef struct {Vec pull;float twist;} FibreLayer;
typedef struct {FibreLayer muscle,fascia,fat,skin;} FibreBand;
// Transverse lag and velocity relative to the moving attachment.
// Each side has an upper limb, lower limb and trunk attachment.
typedef struct {Vec deep,velocity,skin,rate;} TissueLag;
typedef struct {TissueLag side[2][3];} TissueInertia;
typedef struct {Vec drift,rate;} ClothLag;
typedef struct {ClothLag side[2][3];} GarmentInertia;
void advanceDrape(Vec *drift,Vec *rate,Vec impulse,float force,float dt);
void moveTissue(TissueLag *q,Vec deltaV,float tension,float contact,float dt);
void offsetLayers(FibreBand *bands,const TissueLag *lag,float weight);
// A shared tensile path can act on more than one joint. Flexion at
// shoulder, elbow, hip and knee and dorsiflexion at the ankle are positive.
enum { ARM_RAISE, ARM_BEND, HIP_FLEX, KNEE_FLEX, ANKLE_FLEX, FLEX_AXES };
enum { LONG_BICEPS, LONG_TRICEPS, BRACHIALIS, RECTUS_FEMORIS, VASTI,
       HAMSTRINGS, GASTROCNEMIUS, SOLEUS, TIBIALIS, GLUTEUS, PATH_COUNT };
typedef struct {float length,force,belly;} TensilePath;
typedef struct {
    TensilePath path[PATH_COUNT];
    float moment[FLEX_AXES]; // N m about each anatomical axis
} MuscleBank;
typedef struct {
    float support,propel,clear,brake,stabilize;
} Synergy;
typedef struct {FibreBand side[2][FIBRE_REGIONS];MuscleBank bank[2];} FibreField;
void pullTendons(MuscleBank *bank,const float *angle,const float *activation,float height,float width,float strength,float dt);
BOOL crossingTests(void);
void advanceBands(FibreBand *bands,const FibreLayer *target,float dt);
Vec fibreOffset(const FibreLayer *layer,float t,float c,float d,float radius);
BOOL fibreTests(void);
