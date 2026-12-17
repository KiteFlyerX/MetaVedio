#pragma once
#include "core.h"

// Canonical mannequin in metres. +Y points anteriorly, +Z upwards.
// Every component uses its own origin but shares the parent's orientation.
enum {
    SKULL,SPINE,RIBS,PELVIS,ARM_BONES,LEG_BONES,
    NECK_MUSCLE,CHEST_MUSCLE,ARM_MUSCLE,LEG_MUSCLE,
    BRAIN,THROAT,LUNGS,HEART,DIAPHRAGM,LIVER,STOMACH,BOWEL,KIDNEYS,PANCREAS,BLADDER,VESSELS,
    GLOBES,DENTAL,FACE_MUSCLE,CHEEK_FAT,FACE_SKIN,PART_COUNT
};
#define PART_BIT(i) (1u<<(i))
#define BONES_MASK (PART_BIT(NECK_MUSCLE)-1)
#define MUSCLE_MASK (((PART_BIT(BRAIN)-1)^BONES_MASK)|PART_BIT(FACE_MUSCLE))
#define ALL_PARTS (PART_BIT(PART_COUNT)-1)
#define ORGAN_MASK (PART_BIT(FACE_MUSCLE)-PART_BIT(BRAIN))
#define FACE_MASK (PART_BIT(SKULL)|(ALL_PARTS^(PART_BIT(GLOBES)-1)))
typedef struct {
    U32 visible;
    int selected;
    float explode,yaw,pitch,zoom;
    BOOL follow;
} Inspection;
extern const WCHAR *const partNames[PART_COUNT];
void inspectBody(Surface *s,const Project *p,int actor,int frame,Inspection view,int w,int h);
