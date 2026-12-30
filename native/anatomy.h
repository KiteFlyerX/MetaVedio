#pragma once
#include "mesh.h"
#include "study.h"
#include "motion.h"
#include "shoulder.h"
// Film coordinates relative to the actor's moving root, in metres.
typedef struct {
    Vec shoulder,elbow,wrist,palm;
    Vec finger[5][4]; // MCP, PIP, DIP and tip. Thumb uses its base, MCP, IP and tip.
} ArmJoints;
void posedDigits(Rig *rig,const ArmJoints *arm);
enum { VERTEBRAE=24 };
static inline float vertebraHeight(int i){
    return .001f*(i<5?974+31*i:i<17?1129+26*(i-5):1441+21*(i-17));
}
typedef struct {Vec center;Axes axes;} Vertebra;
typedef struct Spine {Vertebra joint[VERTEBRAE];} Spine;
void poseSpine(Spine *spine,const BodyMotion *motion,const Rig *trunk,float turn,float neck);
BOOL spineTests(void);
BOOL collarTest(void);
typedef struct {
    BodyMotion motion;
    Spine spine;
    Axes pelvis;
    FibreField field;
    BOOL hasField;
    ArmJoints arm[2];
    ContactPatch patch[2];
    float width,height;
    Rig trunk,head;
    Shoulder shoulder[2];
} StudyPose;
void poseLimbs(Mesh *mesh,int id,const StudyPose *pose,Vec offset);
Vec bundlePoint(const StudyPose *pose,int part,float side,BOOL leg,Vec point,float t);
void dressArm(Rig *r,Vec socket,Vec elbow,Vec wrist,float side,const Shoulder *q,U32 coat,U32 trim);
ContactPatch sleevePatch(Rig *r,Vec socket,Vec elbow,Vec wrist,float side,const Shoulder *q);
void actorCues(Rig *r,const Project *p,int i,const Object *o,Pose a,int frame);
void authoredCues(Rig *r,const Project *p,int i,const Object *o,Pose a,int frame);
void capturePose(Rig *r,const Object *o,Pose pose,int frame,int fps,StudyPose *study);
static inline void studyHead(Rig *r){
    r->origin=world(r,vec(0,0,1.553f));
    r->pivot=vec(0,0,0);
}
typedef struct {
    float breath,swallow,pulse,jaw;
    float explode;
    int selected;
    U32 visible;
    float gazeX,gazeZ,inhale;
    // Excursion from the resting supports, in millimetres.
    float diaphragmDrop,sternumLift,ribExpansion,larynxLift,clavicleLift;
    float cervicalTurn,shoulderTurn;
    BOOL faceOnly;
    int hair;
    float opening;
    Shoulder shoulder[2];
    const StudyPose *follow;
    const FibreField *field;
    const struct Fabric *coat;
} Anatomy;
Anatomy anatomyAt(const Expression *e,int frame,int fps,int appearance);
void oralStudy(Rig *rig,const Anatomy *body);
void studySurface(Rig *rig,const Anatomy *body,int layer);
void assemble(Rig *rig,const Anatomy *body);
View studyCamera(const Inspection *view,float height,float width,int w,int h,StudyPose *follow);
Vec posedLayer(Rig *layer,StudyPose *follow,int id,float explode);
void skeleton(Rig *rig,const Anatomy *body);
void viscera(Rig *rig,const Anatomy *body);
BOOL organRig(Rig *part,const Rig *rig,const Anatomy *body,int id);
