#pragma once
#include "tumble.h"

// One material domain, in the actor's straightened frame. Coordinates
// stay attached to anatomy, even when two distant limbs touch on stage.
typedef struct {
    int node[4];
    float weight[4];
    Axes frame;
} Binding;
typedef struct {
    int nodes,tets,contacts;
    float minJ,maxJ,volumeError,excursion,indent,slip;
} SolidStats;
typedef struct BodySolid BodySolid;
// Render scratch is reused for the next actor. No previous-frame state
// is required when seeking the timeline or switching camera.
BodySolid *beginSolid(const DropMap *map);
Binding bindSolid(Vec material,Axes axes);
Vec readSolid(const BodySolid *s,const Binding *b);
void pressSolid(BodySolid *s,const Binding *b,Vec shift);
void transmitSolid(BodySolid *s,const Binding *b,Vec traction);
void commitTraction(BodySolid *s);
void relaxSolid(BodySolid *s,int passes);
SolidStats measureSolid(const BodySolid *s);
SolidStats measureEnvelope(const DropMap *map,float breath);
BOOL solidTests(void);
