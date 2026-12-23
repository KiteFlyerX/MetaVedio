#pragma once
#include "fibre.h"

// The simulator works in the actor's initial (right, forward, up) frame.
// These are mass centres, in metres, not preassigned landing positions.
enum { DROP_FRONT,DROP_BACK,DROP_LEFT,DROP_RIGHT,DROP_DIRECTIONS };
enum { D_HIP,D_SHOULDER=2,D_CHEST=4,D_BACK,D_HEAD,
       D_ELBOW,D_WRIST=9,D_HAND=11,D_KNEE=13,D_ANKLE=15,D_TOE=17,D_COUNT=19 };
enum { DROP_SECONDS=3, DROP_HZ=240 };
typedef struct { Vec right,front,up; } Axes;
static inline Vec rotateAxes(const Axes *a,Vec v){
    return add(mul(a->right,v.x),add(mul(a->front,v.y),mul(a->up,v.z)));
}
static inline Vec projectAxes(const Axes *a,Vec v){
    return vec(dot(a->right,v),dot(a->front,v),dot(a->up,v));
}
typedef struct {
    Vec normal,drag;
    float radius,force,depth,rate,fascia,skin;
} Cushion;
typedef struct {
    Vec pos[D_COUNT];
    Axes torso,shoe[2],head;
    Cushion pad[D_COUNT];
    FibreField field;
    float guard,normal,travel,energy,speed;
    int contacts,blocks;
} DropSample;

typedef struct { int direction,level; } DropCue;
typedef struct { Vec centre,half;float c,s; } SolidBox;
typedef struct {
    float height,width,friction;
    DropCue cue;
    int count;
    SolidBox box[OBJECTS];
} DropScene;
// Owned by the single-threaded sampling cache. Only valid until next query.
const DropSample *dropAt(const DropScene *scene,int tick);
BOOL dropTests(void);
