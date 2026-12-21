#include "flight.h"

// Hull of the wood and steel corners followed by projecting handles and
// side rails. Offsets are from the mass centre, never the ground marker.
static const Vec corners[]={
    {-.231f,-.152f,-.1225f},{.231f,-.152f,-.1225f},{.231f,.152f,-.1225f},{-.231f,.152f,-.1225f},
    {-.231f,-.152f,.1225f},{.231f,-.152f,.1225f},{.231f,.152f,.1225f},{-.231f,.152f,.1225f},
    {-.365f,0,.011f},{.365f,0,.011f},{-.365f,.075f,.040f},{.365f,.075f,.040f},
    {-.22f,.232f,.036f},{.22f,.232f,.036f},{-.22f,-.232f,.036f},{.22f,-.232f,.036f}
};
Vec flightPoint(const Flight *q,Vec v){
    return add(mul(q->x,v.x),add(mul(q->y,v.y),mul(q->z,v.z)));
}
float flightRear(const Flight *q){
    float low=1;
    for(int i=0;i<COUNT(corners);i++){
        float y=flightPoint(q,corners[i]).y;
        if(y<low)low=y;
    }
    return q->center.y+low;
}
float flightGap(const Flight *q){
    float low=1;
    for(int i=0;i<COUNT(corners);i++){
        float z=flightPoint(q,corners[i]).z;
        if(z<low)low=z;
    }
    return q->center.z+low;
}
float flightYaw(const Flight *q){
    float lo=0,hi=PI;
    for(int i=0;i<19;i++){
        float mid=.5f*(lo+hi);
        if(cosine(mid)*root(q->x.y*q->x.y)-sine(mid)*q->x.x>0)lo=mid;
        else hi=mid;
    }
    return (q->x.y<0?-lo:lo)/DEG;
}
// Inertia divided by mass, projected onto the current material axes.
static Vec inertia(const Flight *q,Vec v,BOOL inverse){
    const float a=.01270f,b=.02279f,c=.02549f;
    return flightPoint(q,vec(dot(v,q->x)*(inverse?1/a:a),
        dot(v,q->y)*(inverse?1/b:b),dot(v,q->z)*(inverse?1/c:c)));
}
static void fly(Flight *q,float dt){
    q->center=add(q->center,mul(q->velocity,dt));
    q->center.z-=4.905f*dt*dt;
    q->velocity.z-=9.81f*dt;
    // Keep angular momentum through a torque-free rotation.
    Vec angular=inertia(q,q->spin,FALSE);
    float speed=root(dot(q->spin,q->spin));
    if(speed<.000001f)return;
    Vec axis=mul(q->spin,1/speed);
    float c=cosine(speed*dt),s=sine(speed*dt);
    Vec x=q->x,y=q->y;
    q->x=unit(add(add(mul(x,c),mul(cross(axis,x),s)),mul(axis,(1-c)*dot(axis,x))));
    y=add(add(mul(y,c),mul(cross(axis,y),s)),mul(axis,(1-c)*dot(axis,y)));
    q->z=unit(cross(q->x,y));q->y=cross(q->z,q->x);
    q->spin=inertia(q,angular,TRUE);
}
static float inverseMass(const Flight *q,Vec arm,Vec n){
    Vec angular=cross(arm,n);
    return 1+dot(angular,inertia(q,angular,TRUE));
}
static void impulse(Flight *q,Vec arm,Vec change){
    q->velocity=add(q->velocity,change);
    q->spin=add(q->spin,inertia(q,cross(arm,change),TRUE));
}
static void resolve(Flight *q,float mass){
    float gap=flightGap(q);
    if(gap>.000002f)return;
    q->center.z-=gap;q->hit=1;
    Vec up={0,0,1};
    for(int pass=0;pass<9;pass++)for(int i=0;i<COUNT(corners);i++){
        Vec arm=flightPoint(q,corners[i]);
        if(q->center.z+arm.z>.0005f)continue;
        Vec v=add(q->velocity,cross(q->spin,arm));
        if(v.z>=0)continue;
        float push=-v.z*(v.z<-.42f?1.14f:1)/inverseMass(q,arm,up);
        impulse(q,arm,mul(up,push));
        q->impact+=mass*push;
        v=add(q->velocity,cross(q->spin,arm));v.z=0;
        float speed=root(dot(v,v));
        if(speed>.000001f){
            Vec dir=mul(v,1/speed);
            float drag=clamp(speed/inverseMass(q,arm,dir),0,.43f*push);
            impulse(q,arm,mul(dir,-drag));
        }
    }
    if(q->z.z>.999997f&&dot(q->velocity,q->velocity)<.00021f&&dot(q->spin,q->spin)<.005f){
        q->z=up;q->x.z=0;q->x=unit(q->x);q->y=cross(up,q->x);
        q->center.z=.1225f;q->spin=q->velocity=vec(0,0,0);q->rest=1;
    }
}
void advanceFlight(Flight *q,float mass,float dt){
    q->impact=0;
    if(q->rest||dt<=0)return;
    Flight next=*q;
    fly(&next,dt);
    // Bracket first touch within the time step. Apply the collision
    // impulse at that instant and keep the remaining flight time.
    if(flightGap(q)>.000002f&&flightGap(&next)<0){
        float a=0,b=dt;
        for(int j=0;j<11;j++){
            float mid=(a+b)*.5f;
            Flight probe=*q;fly(&probe,mid);
            if(flightGap(&probe)>0)a=mid;else b=mid;
        }
        fly(q,b);resolve(q,mass);
        if(!q->rest){fly(q,dt-b);resolve(q,mass);}
    }else{*q=next;resolve(q,mass);}
}
BOOL flightTests(void){
    for(int i=-1;i<2;i++){
        Flight q={.center={0,.38f,1.1f},.velocity={.23f,.40f,-.29f},
            .spin={.32f*i,1.12f,.24f},.x={1,0,0},.y={0,1,0},.z={0,0,1}};
        int first=0;
        for(int j=1;j<=960;j++){
            advanceFlight(&q,20,1.f/240);
            if(!(flightGap(&q)>=-.00001f&&dot(q.x,q.x)>.9999f&&dot(q.z,q.z)<1.0001f))return FALSE;
            if(q.impact&&!first)first=j;
        }
        if(first<80||first>120||!q.rest||!q.hit||!flightYaw(&q)||q.center.y<.48f)return FALSE;
    }
    return TRUE;
}
