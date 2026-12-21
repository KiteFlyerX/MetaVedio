#include "rigid.h"

static float lowest(const Solid *s,float angle,int *index){
    float z=1e6f;
    for(int i=0;i<s->count;i++){
        float h=tip(s->rim[i],angle).z;
        if(h<z){z=h;*index=i;}
    }
    return z;
}
float solidBottom(const BodyState *b,const Solid *s){
    int i;
    return b->center.z+lowest(s,b->tilt,&i);
}
// Sequential impulses at the contact points. Recompute contact velocity
// after the normal impulse, then project the two tangential components
// onto a Coulomb friction disk. Only approaching contacts can push.
static void contact(BodyState *b,const Solid *s,Vec arm,float bounce){
    float inverse=1/s->mass,rot=1/s->inertia;
    float speed=b->velocity.z-arm.x*b->spin;
    if(speed>=0)return;
    float j=-(1+bounce)*speed/(inverse+arm.x*arm.x*rot);
    b->velocity.z+=j*inverse;
    b->spin-=j*arm.x*rot;
    b->normalImpulse+=j;
    float x=-(b->velocity.x+arm.z*b->spin)/(inverse+arm.z*arm.z*rot);
    float y=-b->velocity.y*s->mass;
    float len=root(x*x+y*y);
    float scale=len>0?clamp(s->friction*j/len,0,1):0;
    b->velocity.x+=scale*x*inverse;b->velocity.y+=scale*y*inverse;
    b->spin+=scale*x*arm.z*rot;
}
void advanceSolid(BodyState *b,const Solid *s,float floorZ,float dt){
    b->normalImpulse=0;
    if(b->sleeping||dt<=0)return;
    b->velocity.z-=9.81f*dt;
    b->center=add(b->center,mul(b->velocity,dt));
    b->tilt+=dt*b->spin;
    int deep=0;
    float bottom=lowest(s,b->tilt,&deep);
    float depth=floorZ-b->center.z-bottom;
    if(depth<0)return;
    b->contactMade=TRUE;
    b->center.z=floorZ-bottom;
    Vec corner=tip(s->rim[deep],b->tilt);
    float approach=corner.x*b->spin-b->velocity.z;
    contact(b,s,corner,approach>.38f?s->restitution:0);
    // Only sleep after two separated contacts straddle the centre.
    // A box still balanced on a single corner must continue to turn.
    float left=0,right=0;
    for(int pass=0;pass<8;pass++)for(int i=0;i<s->count;i++){
        Vec arm=tip(s->rim[i],b->tilt);
        if(arm.z>bottom+.00052f)continue;
        if(arm.x<left)left=arm.x;
        if(arm.x>right)right=arm.x;
        contact(b,s,arm,0);
    }
    if(left<0&&right>0&&dot(b->velocity,b->velocity)<.0001f&&b->spin*b->spin<.0036f){
        b->velocity=vec(0,0,0);b->spin=0;b->sleeping=1;
        if(b->tilt*b->tilt<.000006f){
            b->tilt=0;b->center.z=floorZ-lowest(s,0,&deep);
        }
    }
}
BOOL rigidTests(void){
    static const Vec corners[]={{-.23f,0,-.12f},{.23f,0,-.12f},{-.23f,0,.12f},{.23f,0,.12f}};
    for(int k=0;k<3;k++){
        float mass=k==0?1.f:24.f;
        Solid solid={corners,COUNT(corners),mass,.0224f*mass,.51f,.18f};
        BodyState b={vec(0,0,1.12f),vec(.18f,.23f,0),k==0?0:k==1?.21f:-.21f};
        int hits=0;
        for(int j=0;j<720;j++){
            advanceSolid(&b,&solid,0,1.f/240);
            if(solidBottom(&b,&solid)<-.00001f)return FALSE;
            if(b.normalImpulse>0)hits++;
            if(j==59&&(b.center.z<.80f||b.center.z>.83f||hits))return FALSE;
        }
        if(!hits||!b.sleeping||b.tilt!=0||dot(b.velocity,b.velocity)>0)return FALSE;
        Vec end=b.center;advanceSolid(&b,&solid,0,1.f/240);
        if(dot(sub(b.center,end),sub(b.center,end))>0)return FALSE;
    }
    return TRUE;
}
