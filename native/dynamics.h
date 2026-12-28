#pragma once
#include "response.h"
#include "fibre.h"

// Right-handed coordinates at the actor's mark. X right, Y forward, Z up.
// Momentum is stored in this fixed frame, not along a moving bone.
enum { HIP_RING, LUMBAR, THORAX, SHOULDER_L, ELBOW_L=SHOULDER_L+2,
    WRIST_L=ELBOW_L+2, FEMUR_L=WRIST_L+2, TIBIA_L=FEMUR_L+2, NECK=TIBIA_L+2, ROTORS };
enum { REFLEX_TICKS=12 };
typedef struct {Vec v;float w;} Rotation;
typedef struct {
    struct Tendon {float length,arm,stretch,tension,belly;} path[2];
    Vec positive,negative,torque;
    Vec delay[REFLEX_TICKS];
    float fatigue;
} Motor;
typedef struct {
    float breadth,stature;
    int routed;
    float load[2],flexion[2],rate[2]; // stance, load-induced knee flexion and speed
    Rotation pose[ROTORS];
    Vec angle[ROTORS],momentum[ROTORS],axis[ROTORS];
    float axial[ROTORS],transverse[ROTORS];
    Vec applied,ground,ankle[2],rounding;
    Vec plantar[2]; // moment of the sole normal load about each ankle, N m
    float scale,prepare,strength,endurance;
    float stride[2]; // signed cross-limb drive, zero outside locomotion
    float guard[2],cushion[2]; // anticipatory reach and compressive arm load
    Motor muscle[ROTORS];
    FibreField field;
    int cursor;
} LinkSystem;
void advanceFibres(LinkSystem *s,float dt);
// Retain small braking impulses after a much larger contact impulse.
static inline void sumImpulse(Vec *sum,Vec *rounding,Vec impulse){
    Vec y=sub(impulse,*rounding),t=add(*sum,y);
    *rounding=sub(sub(t,*sum),y);
    *sum=t;
}
void setupLinks(LinkSystem *s,float width,float height);
void applyMoment(LinkSystem *s,int part,Vec angularImpulse);
void turnLinks(LinkSystem *s,float leftSupport,float rightSupport,float dt);
// Measured ground moments replace the default ankle constraint. They
// already include both pressure and tangential contact forces.
typedef struct {
    Vec moment[2];
    Synergy pool[2];
    float extend[2],ankle[2],swing[2];
    // Anatomical axes follow the moving support frame. Angular momentum
    // and the ground reaction always stay in the original world frame.
    float heading,travel;
    Vec gaitAngles[2]; // hip, knee, ankle flexion from hip-to-shoe reach
} StanceDrive;
void stepSupported(LinkSystem *s,const StanceDrive *stance,float dt);
Vec linkSpin(const LinkSystem *s);
float motorLevel(const Motor *m);
static inline float totalSpin(const LinkSystem *s){return linkSpin(s).z;}
BOOL driveTests(void);
BOOL jointTests(void);
float tendonMoment(LinkSystem *s,int link,float angle,float speed,float capacity,float dt);
BOOL tendonTests(void);

enum { THUMB_PAD,INDEX_PAD,MIDDLE_PAD,RING_PAD,LITTLE_PAD,PALM_PAD,PATCHES };
typedef struct {
    PadState surface;
    float pressure,shear,traction,compression,lateral;
} FingerPad;
typedef struct {
    FingerPad pad[PATCHES];
    float normal,shear,traction,offset,dragOffset,closure;
} HandLoad;
// Clearances and normal compression in metres. Each pad has a separate
// travel limit, friction cone and elastic shear history. Index 5 = heel.
void grasp(HandLoad *h,float desired,float tilt,float travel,float mu,float pull,float dt);
BOOL dynamicsTests(void);
