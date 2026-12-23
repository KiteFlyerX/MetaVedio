#pragma once
#include "motion.h"
#include "response.h"
#include "dynamics.h"

// Positions in metres along the line joining the two standing actors.
// Positive travel is toward the helper. Normal and shear sum both hands.
typedef struct {
    float travel,back,drop,velocity,recoil,down;
    float normal,friction,reach,indent,first,step[2],time;
    PadState pad;
    float give,giveRate,impulse,liftImpulse;
    float capture[2],liftOff[2],plant[2];
} BraceState;
#define BRACE_GAP .79f
#define BRACE_SECONDS 4
enum { STEADY, PARTNER_PUSH, PARTNER_PULL, OFF_AXIS_HIT, OBLIQUE_PUSH, PREPARED_PUSH };
static inline BOOL oblique(const Brace *b){return b->event==OBLIQUE_PUSH||b->event==PREPARED_PUSH;}
static inline BOOL directed(const Brace *b){return b->level||b->event==PARTNER_PUSH||b->event==PARTNER_PULL||oblique(b);}
static inline float handGap(const Brace *b){return directed(b)?.67f:BRACE_GAP;}
typedef struct {
    Vec entry,velocity,feet[2],hand[2],knee[2];
    float start,age,turn,heading,footYaw[2],travel,stop;
    float height,down,pitch,guard,palm[2],pad[2],open[2],roll[2],rise;
    float sole[2],impulse,peak,impact,initialDown;
} Fall;
typedef struct {
    BraceState state;
    struct Recovery {
        Fall fall;
        Vec center,speed,foot[2],cop,start,goal,base,hand,wallSpin;
        float yaw[2],heading,takeYaw,landYaw,lift,land,next,flight,dip;
        float wallStart,reach,normal,shear,braking,lean,release;
        int active,steps,closing,side;
        struct Sole {
            float heel,inner,outer,toes,normal;
            float pressure[4],compression[4]; // kPa, metres
            Vec point;
        } shoe[2];
    } balance;
    LinkSystem body[2];
    HandLoad hand[2]; // indexed by the recipient's left/right sleeve
    PadState sleeve[2];
    float force,torque,defect;
    Vec moment,orbital,rounding,errors;
    float lateral,sideVelocity[2],sideShift[2];
    int swing[2];
} Exchange;
// Relative time starts at the disturbance, .60 s after taking marks.
// A returned entry is only borrowed until the next evaluation.
const Exchange *exchangeAt(const Brace *pair,float time);
BOOL planExchange(Project *p,int subject,int partnerId,int frame,BOOL assist,int event,int mirror,WCHAR *error);
BOOL planEffort(Project *p,int subject,int peer,int frame,BOOL assist,int event,int mirror,int level,WCHAR *error);
void recoverStep(Exchange *x,const Brace *pair,float t,float dt);
void solePressure(struct Sole *s,float w);
void recoverPose(BodyMotion *m,const Exchange *x,const Brace *pair);
void loseFooting(Exchange *x,const Brace *pair,float t);
void fallStep(Exchange *x,const Brace *pair,float t,float dt);
void fallPose(BodyMotion *m,const Exchange *x);
static inline float handLimit(const struct Recovery *r,int k){return k==r->side?.443f:.408f;}
Pose recoveredMark(Pose mark,const Brace *pair);
BOOL recoveryTests(void);
BraceState braceAt(const Brace *pair,float seconds);
void bracePosture(BodyMotion *body,const BraceState *s,const Brace *p,int helper);
BOOL braceDynamicsTests(void);
BOOL planBrace(Project *p,int subject,int partnerId,int frame,BOOL assist,WCHAR *error);
BOOL validBrace(const Project *p,int j);
BOOL braceClear(const Project *p,int j);
static inline BOOL braceMember(const Beat *b,int id){
    return b&&b->action==STUMBLE&&(b->actor==id||b->target==id);
}
