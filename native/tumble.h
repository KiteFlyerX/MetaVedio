#pragma once
#include "fibre.h"

// The simulator works in the actor's initial (right, forward, up) frame.
// These are mass centres, in metres, not preassigned landing positions.
enum { DROP_FRONT,DROP_BACK,DROP_LEFT,DROP_RIGHT,DROP_DIRECTIONS };
enum { D_HIP,D_SHOULDER=2,D_CHEST=4,D_BACK,D_HEAD,
       D_ELBOW,D_WRIST=9,D_HAND=11,D_KNEE=13,D_ANKLE=15,D_TOE=17,D_COUNT=19 };
enum { DROP_SECONDS=3, RISE_SECONDS=4, DROP_HZ=240 };
enum { RISE_NONE,RISE_PRONE,RISE_SEATED,RISE_BRACED,RISE_WAIT };
enum { RISE_DOWN,RISE_REACH,RISE_PUSH,RISE_PLANT,RISE_EXTEND,RISE_BALANCE };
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
// Positive bend closes the joint. Order is knee, elbow, then side.
// Each musculotendon pair stores flexor first, extensor second.
typedef struct {
    float bend,activation[2],force[2],shortening[2],moment;
} JointDrive;
typedef struct { Vec drift,rate,velocity; } Drape;
typedef struct {
    Vec pos[D_COUNT];
    Axes torso,shoe[2],head;
    Cushion pad[D_COUNT];
    FibreField field;
    JointDrive joint[2][2];
    Drape cloth[D_COUNT];
    float guard,normal,travel,energy,speed;
    float palmWall[2],reach[2];
    Vec cheekLag;
    float skinLag;
    int contacts,blocks,strategy,phase;
    Pose stand;
} DropSample;
void fitDrape(DropSample *sample,const GarmentInertia *garment);

typedef struct { Vec centre,half;float c,s; } SolidBox;
typedef struct {
    Vec point[D_COUNT],velocity[D_COUNT],linear,spin,aim;
    Vec headRight,headUp;
    float mass,load[2],alert,fatigue[2];
    FibreField field;
    TissueInertia lag;
    GarmentInertia garment;
} DropEntry;
typedef struct {
    float height,width,friction;
    DropCue cue;
    DropEntry entry; // zero mass selects the original standing trial
    int count;
    SolidBox box[OBJECTS];
} DropScene;
// Owned by the single-threaded sampling cache. Only valid until next query.
const DropSample *dropAt(const DropScene *scene,int tick);
BOOL movingClear(const DropScene *scene,int fps);
void prepareDrop(DropScene *s,const Project *p,int index,const Beat *b);
enum { GEL_EDGE=5, GEL_POINTS=GEL_EDGE*GEL_EDGE*GEL_EDGE, GEL_TETS=6*4*4*4 };
typedef struct {
    Axes basis;
    Vec offset[GEL_POINTS];
    float minVolume,maxVolume,volume,bulge;
} Gel;
typedef struct {
    DropScene scene;
    DropSample snapshot;
    const DropSample *sample;
    Vec origin;
    float c,s;
    int active[D_COUNT],count;
    Gel gel[D_COUNT];
} DropMap;
void solveGel(Gel *g,const Cushion *q);
void warpGel(const DropMap *map,Vec base,Vec *out,Vec *normal);
Vec clipDrop(const DropMap *m,Vec out);
void deformDrop(const DropMap *map,Vec *point,Vec *normal);
void rebaseRise(DropMap *map,Pose mark);
const Beat *lastDrop(const Project *p,int actor,int frame);
const DropSample *dropPose(const Project *p,int i,const Beat *b,int frame,DropMap *map);
BOOL validDrop(const Project *p,int j,int index);
BOOL planDrop(Project *p,int i,int first,int direction,int level);
BOOL planRise(Project *p,int i,int first,int direction,int level);
BOOL finishMovingDrop(Project *p,int index,int j,BOOL rise);
void seedFromWalk(DropEntry *entry,const Project *p,int index,int j);
BOOL riseClear(const Project *p,int j);
BOOL volumeDropTests(void);
BOOL dropTests(void);
BOOL riseTests(void);
