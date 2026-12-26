#pragma once
#include "core.h"

// Local frame of each segment. XY is a transverse shift in metres,
// Z the peak excursion towards its tendon, and twist is in radians.
enum { SOFT_UPPER, SOFT_FOREARM, SOFT_THIGH, SOFT_CALF, SOFT_COAT, SOFT_TRAP, FIBRE_REGIONS };
typedef struct {Vec pull;float twist;} FibreLayer;
typedef struct {FibreLayer muscle,fascia,fat,skin;} FibreBand;
typedef struct {FibreBand side[2][FIBRE_REGIONS];} FibreField;
void advanceBands(FibreBand *bands,const FibreLayer *target,float dt);
Vec fibreOffset(const FibreLayer *layer,float t,float c,float d,float radius);
BOOL fibreTests(void);
