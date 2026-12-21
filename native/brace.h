#pragma once
#include "motion.h"

// Positions in metres along the line joining the two standing actors.
// Positive travel is toward the helper. The hand pair shares one resultant.
typedef struct {
    float travel,back,drop,velocity,recoil,down;
    float normal,friction,reach,indent,first,step[2],time;
} BraceState;
#define BRACE_GAP .79f
#define BRACE_SECONDS 4
BraceState braceAt(const Brace *pair,float seconds);
void bracePosture(BodyMotion *body,const BraceState *s,const Brace *p,int helper);
BOOL braceDynamicsTests(void);
BOOL planBrace(Project *p,int subject,int partnerId,int frame,BOOL assist,WCHAR *error);
BOOL validBrace(const Project *p,int j);
BOOL braceClear(const Project *p,int j);
static inline BOOL braceMember(const Beat *b,int id){
    return b&&b->action==STUMBLE&&(b->actor==id||b->target==id);
}
