#include "shoulder.h"

static float smooth(float t){
    t=clamp(t,0,1);
    return t*t*(3-2*t);
}
static float lobe(float x,float radius){
    float u=x/radius;
    return smooth(1-u*u);
}
// Evaluate the authored envelope at fractional frames. The arm leads the
// wrist, and deceleration takes longer than lift-off. Both endpoints rest.
float reachAt(const Beat *beat,float frame){
    if(!beat||beat->action!=GREET||beat->last<=beat->first)return 0;
    float u=(frame-beat->first)/(beat->last-beat->first);
    return smooth(u/.44f)*smooth((1-u)/.49f);
}
Shoulder shoulderAt(Vec base,float width,float side,float arm,float bend,float velocity){
    Shoulder q={0};
    q.width=width;
    // The sloped resting humerus is already inclined in the sleeve.
    // Elevation recruits the scapula progressively beyond the first arc.
    float a=clamp(arm-.115f,-1.68f,2.65f);
    float lift=clamp(a,0,2.65f);
    float back=clamp(-a,0,1.68f);
    q.rotation=.55f*smooth((lift-.10f)/1.76f);
    q.protraction=smooth(lift/1.38f)-.35f*smooth(back/1.12f);
    q.flexion=clamp(a/1.45f,-1,1);
    q.compression=smooth((bend-.33f)/1.54f);
    q.lag=clamp(velocity*.19f,-1,1)*smooth((lift+back)/.48f);
    float tension=.73f*sine(clamp(lift,0,PI*.5f))+.28f*sine(back);
    q.activation=clamp(tension+.16f*q.compression*lift+.10f*q.lag,0,1);
    float reach=q.protraction;
    float up=.064f*sine(q.rotation)+.006f*q.activation+.002f*q.lag;
    q.socket=add(base,vec(-side*width*(.013f*reach+.007f*q.rotation*q.rotation),
                           width*(.032f*reach+.002f*q.lag),up));
    return q;
}
// Roll the blade around the glenoid, then slide it on the curved back.
// The humeral attachment stays coincident with the shoulder socket.
Vec scapulaPoint(const Shoulder *q,float side,Vec rest){
    if(q->width<=0)return rest;
    float x=rest.x*side-.174f,z=rest.z-1.394f;
    float c=cosine(q->rotation),s=sine(q->rotation);
    float lateral=x*c-z*s;
    float oldX=x+.174f,newX=lateral+.174f;
    float curve=1.85f*(newX*newX-oldX*oldX);
    // The anterior socket travels farther forward than the blade. Slide
    // posterior points tangentially instead of driving them into the ribs.
    float posterior=smooth((-rest.y-.016f)/.058f);
    float travel=(1-posterior)*q->socket.y/q->width+
        posterior*(.80f*curve-.005f*q->protraction);
    return add(rest,vec(side*(lateral-x)+q->socket.x/q->width,
        travel,x*s+z*(c-1)+q->socket.z));
}
// A shortening muscle thickens proximally. Narrow the insertion and
// displace the crest toward the recruited bundle rather than scaling a limb.
float deltoidScale(const Shoulder *q,float t,float anterior){
    float crest=.21f-.055f*q->activation-.018f*q->lag;
    float belly=lobe(t-crest,.31f);
    float tendon=lobe(t-.48f,.20f);
    return 1+q->activation*(belly*(.138f+.056f*anterior*q->flexion)-.058f*tendon);
}
// Pull the low side of the exposed neck along with the moving fascia.
// The weight vanishes at the jaw and the centre of the throat.
Vec neckStretch(const Shoulder *q,float side,float lateral,float z){
    float load=smooth(lateral)*smooth((1.598f-z)/.093f);
    return mul(vec(q->socket.x*.21f+side*.003f*q->activation,
        q->socket.y*.21f,q->socket.z*.32f),load);
}
static BOOL nearPoint(Vec a,Vec b){
    Vec d=sub(a,b);return dot(d,d)<1e-10f;
}
BOOL shoulderTestCases(void){
    Beat b={1,0,GREET,12,84};
    if(reachAt(&b,12)||reachAt(&b,84)||reachAt(&b,48)!=1)return FALSE;
    for(int j=-1;j<=1;j+=2){
        float side=(float)j;
        Vec origin={0},socket=vec(side*.174f,-.002f,1.394f);
        Shoulder q=shoulderAt(origin,1,side,.115f,0,0);
        if(!nearPoint(scapulaPoint(&q,side,socket),socket)||q.activation)return FALSE;
        Vec prior=socket;
        for(int f=12;f<=84;f++){
            float t=reachAt(&b,(float)f);
            q=shoulderAt(origin,1,side,.115f+t*1.22f,.45f+t,0);
            Vec tip=scapulaPoint(&q,side,socket);
            Vec delta=sub(tip,prior);
            if(!nearPoint(tip,add(socket,q.socket))||dot(delta,delta)>.00005f)return FALSE;
            if(!nearPoint(neckStretch(&q,side,1,1.61f),origin))return FALSE;
            if(f==48){
                Vec blade=vec(.085f*side,-.098f,1.224f);
                Vec slide=sub(scapulaPoint(&q,side,blade),blade);
                if(slide.x*side<.03f||q.socket.y<.02f||q.socket.z<.018f||
                   deltoidScale(&q,.18f,1)<1.09f||deltoidScale(&q,.48f,1)>=1||
                   neckStretch(&q,side,1,1.536f).z<.002f)return FALSE;
            }
            prior=tip;
        }
        if(!nearPoint(prior,socket))return FALSE;
    }
    return TRUE;
}
