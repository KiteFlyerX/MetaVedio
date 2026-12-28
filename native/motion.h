#pragma once
#include "core.h"
#include "load.h"

// Local metres, prior to instance scaling. The support shoe is anchored
// in world space, with its ankle derived from the sole and pitch.
typedef struct {
    Vec hip,knee,ankle,sole;
    float yaw,pitch,flight,thighDrive,calfDrive;
    // Positive vertical reaction in body weights. Progress runs from
    // heel contact to toe-off and is zero in flight.
    float reaction,stancePhase;
    float cushion[4]; // heel, local +X forefoot, local -X forefoot, toes
    float kneeLoad; // normal force in N on a planted patella
} LegPose;
// Runtime muscle activity on the front and back of each limb.
typedef struct {float front,back;} MusclePair;
typedef struct {
    LegPose leg[2];
    Vec center;
    float twist,lean,swing,effort,bank,pelvis,kneeTurn[2];
    float roll,pelvicRoll,headPitch,neckYaw;
    Vec lumbar,blade[2]; // curvature residual, scapular travel (m) and rotation (rad)
    float fold; // deep protective crouch
    int driven,recruited,walking;
    // Additional rotations about the shoulder and elbow, in radians.
    float shoulderLift[2],elbowFlex[2],abduction[2];
    float restArm[2],restElbow[2];
    MusclePair limb[2][4];
    LoadPose load;
    Vec pressure;
    float rightSupport;
    float run; // speed-dependent change from double support to flight
} BodyMotion;
float seatWeight(const Beat *transition,int frame);
void solveKnee(LegPose *leg,float poleYaw);
BodyMotion bodyMotion(const Object *o,Pose pose,const Beat *beat,const Route *route,
    int frame,int fps,float width,float height,float seated,float cushion);
BOOL motionTestCases(void);
