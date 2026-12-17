#pragma once
#include "core.h"

// Canonical mannequin in metres. +Y points anteriorly, +Z upwards.
// Every component uses its own origin but shares the parent's orientation.
enum {
    SKULL,SPINE,RIBS,PELVIS,ARM_BONES,LEG_BONES,
    NECK_MUSCLE,CHEST_MUSCLE,ARM_MUSCLE,LEG_MUSCLE,
    BRAIN,THROAT,LUNGS,HEART,DIAPHRAGM,LIVER,STOMACH,BOWEL,KIDNEYS,PANCREAS,BLADDER,VESSELS,
    GLOBES,DENTAL,PART_COUNT
};
#define PART_BIT(i) (1u<<(i))
#define BONES_MASK (PART_BIT(NECK_MUSCLE)-1)
#define MUSCLE_MASK ((PART_BIT(BRAIN)-1)^BONES_MASK)
#define ALL_PARTS (PART_BIT(PART_COUNT)-1)
#define ORGAN_MASK (ALL_PARTS^(MUSCLE_MASK|BONES_MASK))
typedef struct {
    U32 visible;
    int selected;
    float explode,yaw,pitch,zoom;
} Inspection;
extern const WCHAR *const partNames[PART_COUNT];
void inspectBody(Surface *s,const Project *p,int actor,int frame,Inspection view,int w,int h);
