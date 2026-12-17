#include "load.h"

// Quintic point-to-point motion has zero acceleration at both ends.
// Compute its second derivative in seconds, so the same beat has the
// same inertial reaction at any project frame rate.
static float ramp(float t,float a,float b){
    if(t<=a)return 0;
    if(t>=b)return 1;
    float u=(t-a)/(b-a);
    return clamp(u*u*u*(10+u*(6*u-15)),0,1);
}
static float acceleration(float t,float a,float b,float seconds){
    float u=clamp((t-a)/(b-a),0,1),dt=seconds*(b-a);
    return 60*u*(1-u)*(1-2*u)/(dt*dt);
}
// A short, damped response to the force at each handle. Replay from
// the recent equilibrium to recover lag on pickup and rebound on landing.
// The grip stays at the prop while the shoulder and knees take the shock.
static void support(LoadPose *p,float travel,float start,float high,float down,float land){
    float inv=1/(60*p->seconds),x=0,v=0;
    for(int j=24;j>=0;j--){
        float u=p->phase-j*inv;
        float az=travel*(acceleration(u,start,high,p->seconds)-acceleration(u,down,land,p->seconds));
        float share=ramp(u,.245f,start)-ramp(u,land,.787f);
        float force=p->mass*clamp(9.81f+az,0,25)*share;
        float rest=force*(p->kind==LIFT_CRATE?.5f:1)/4100;
        if(j==24)x=rest;
        v+=(625*(rest-x)-30*v)/60;
        x+=v/60;
        if(!j)p->force=force;
    }
    p->compression=clamp(x,-.003f,.024f);
}
LoadPose sampleLoad(int kind,float phase,float seconds){
    LoadPose p={0};
    if(!lifting(kind)||seconds<=0)return p;
    p.kind=kind;p.seconds=seconds;
    p.phase=clamp(phase,0,1);
    float t=p.phase;
    BOOL box=kind==LIFT_CRATE;
    p.mass=box?14.f:kind==LIFT_BOTTLE?1.f:.16f;
    float weight=root(p.mass/14.f);
    // Close the fingers before transferring support from the table.
    // A heavy object has a longer preload and a shorter flight.
    p.focus=ramp(t,0,.105f)-ramp(t,.80f,.98f);
    p.reach=ramp(t,.026f,.206f)-ramp(t,.809f,.987f);
    p.grip=ramp(t,.193f,.251f)-ramp(t,.764f,.825f);
    float start=.259f+.067f*weight,high=.401f+.12f*weight;
    float down=.599f-.044f*weight,land=.735f+.022f*weight;
    float travel=box?.22f:kind==LIFT_BOTTLE?.30f:.38f;
    p.lift=ramp(t,start,high)-ramp(t,down,land);
    support(&p,travel,start,high,down,land);
    float tuck=ramp(t,start+.009f,high+.034f)-ramp(t,down,land-.013f);
    p.prop=vec(box?0:.18f-.044f*tuck,box?.50f-.166f*tuck:.47f-.21f*tuck,.80f+travel*p.lift);
    // External moment at the pelvis, shared by two hands for the crate.
    float torque=p.force*p.prop.y*(box?.5f:1);
    p.effort=clamp(.13f*weight*p.grip+.87f*root(torque/34.f),0,1);
    float bend=ramp(t,.008f,.198f)-ramp(t,.809f,.992f);
    float drive=ramp(t,start-.032f,high)-ramp(t,down-.02f,land);
    float settle=ramp(t,land-.043f,land)-ramp(t,land,.841f);
    p.squat=clamp((.209f+.535f*weight)*bend+10.8f*p.compression
        -(.186f+.61f*weight)*drive+.141f*weight*settle,0,1);
    p.lean=(.37f+.185f*weight)*bend-(.328f+.255f*weight)*drive;
    p.twist=box?0:.157f*bend-.103f*drive;
    return p;
}
LoadPose beatLoad(const Beat *b,int frame,int fps){
    if(!b||!lifting(b->action)||fps<=0||frame<b->first||frame>b->last||b->last<=b->first)
        return (LoadPose){0};
    float length=(float)(b->last-b->first);
    return sampleLoad(b->action,(frame-b->first)/length,length/fps);
}
