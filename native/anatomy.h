#pragma once
#include "mesh.h"
#include "study.h"
typedef struct {
    float breath,swallow,pulse,jaw;
    float explode;
    int selected;
    U32 visible;
    float gazeX,gazeZ,inhale;
    // Excursion from the resting supports, in millimetres.
    float diaphragmDrop,sternumLift,ribExpansion,larynxLift,clavicleLift;
    float cervicalTurn,shoulderTurn;
} Anatomy;
Anatomy anatomyAt(const Expression *e,int frame,int fps,int appearance);
void oralStudy(Rig *rig,const Anatomy *body);
void assemble(Rig *rig,const Anatomy *body);
View studyCamera(const Inspection *view,float height,float width,int w,int h);
void skeleton(Rig *rig,const Anatomy *body);
void viscera(Rig *rig,const Anatomy *body);
BOOL organRig(Rig *part,const Rig *rig,const Anatomy *body,int id);
