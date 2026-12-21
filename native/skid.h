#pragma once
#include "brace.h"
#include "flight.h"
#include "slip.h"

typedef struct {
    BraceState arm;
    float shoe,slide,deficit,tilt,spin,release;
    float stride,plant,benchForce,step;
    Vec launch;
    Flight box;
} Skid;
static inline BOOL skidPeer(const Beat *b,const Route *r,int id){
    return b&&r&&b->action==HAUL&&skidding(r)&&id>0&&r->carry.skid.peer==id;
}
static inline float skidTime(const Route *r,float phase){return slipAge(r,phase)+.18f;}
Skid skidAt(const Route *r,float age);
void skidLoad(LoadPose *p);
void skidBody(BodyMotion *m,const Route *r,const Skid *s,BOOL helper);
BOOL skidTests(void);
BOOL planSkid(Project *p,int i,int frame,int cargoId,int peerId,BOOL assist,WCHAR *error);
