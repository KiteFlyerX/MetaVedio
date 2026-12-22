#include "contact.h"

static float sizeOf(Vec v){return root(dot(v,v));}
static float greater(float x,float y){return x>y?x:y;}
static float lesser(float x,float y){return x<y?x:y;}
static Vec along(Capsule c,float u){return mixV(c.a,c.b,u);}

// Closest pair on two finite segments, including parallel and point cases.
// The normal always points from the second body to the first one.
BOOL closestContact(Capsule a,Capsule b,Touch *hit){
    Vec x=sub(a.b,a.a),y=sub(b.b,b.a),z=sub(a.a,b.a);
    float xx=dot(x,x),xy=dot(x,y),yy=dot(y,y),xz=dot(x,z),yz=dot(y,z);
    float det=xx*yy-xy*xy,u=0,v=0;
    if(xx>1e-12f&&yy>1e-12f&&det>1e-6f*xx*yy)
        u=clamp((xy*yz-yy*xz)/det,0,1);
    if(yy>1e-12f)v=clamp((yz+xy*u)/yy,0,1);
    if(xx>1e-12f)u=clamp((xy*v-xz)/xx,0,1);
    Vec d=sub(along(a,u),along(b,v));
    float length=sizeOf(d);
    Vec n;
    if(length>1e-6f)n=mul(d,1/length);
    else{
        n=cross(x,y);
        if(dot(n,n)<1e-12f){
            Vec axis=xx>yy?x:y;
            n=cross(axis,vec(0,0,1));
            if(dot(n,n)<1e-12f)n=vec(1,0,0);
        }
        n=unit(n);
    }
    *hit=(Touch){n,u,v,a.radius+b.radius-length,1};
    return hit->depth>0;
}
static Capsule interpolate(Capsule a,Capsule b,float t){
    return (Capsule){mixV(a.a,b.a,t),mixV(a.b,b.b,t),a.radius+(b.radius-a.radius)*t};
}
// Advance to the earliest possible crossing of the separating plane. The
// fastest endpoint on each side bounds any interior point, even if the
// closest feature changes from the side of a limb to its tip mid-frame.
BOOL sweptContact(Capsule fromA,Capsule a,Capsule fromB,Capsule b,Touch *hit){
    float t=0;
    Vec da=sub(a.a,fromA.a),ea=sub(a.b,fromA.b);
    Vec db=sub(b.a,fromB.a),eb=sub(b.b,fromB.b);
    for(int k=0;k<20;k++){
        Touch q;
        closestContact(interpolate(fromA,a,t),interpolate(fromB,b,t),&q);
        if(q.depth>=-.00001f){
            // Allow an existing overlap to separate. Use its old normal
            // only if the centres would pass through to the other side.
            float distance=dot(q.normal,sub(along(a,q.u),along(b,q.v)));
            if(!k&&distance>=0)break;
            q.depth=a.radius+b.radius-distance;
            q.time=t;
            if(q.depth<=0)return FALSE;
            *hit=q;
            return TRUE;
        }
        float speed=greater(dot(q.normal,db),dot(q.normal,eb))-
            lesser(dot(q.normal,da),dot(q.normal,ea))+(a.radius-fromA.radius)+(b.radius-fromB.radius);
        if(speed<=0||-q.depth>speed*(1-t))return FALSE;
        t-=q.depth/speed;
    }
    return closestContact(a,b,hit);
}
BOOL contactGeometryTests(void){
    Capsule wall={{0,0,0},{0,0,1},.06f};
    Capsule hand={{-.4f,-.2f,.5f},{-.4f,.2f,.5f},.04f},end=hand;
    end.a.x=end.b.x=.4f;
    Touch h;
    if(closestContact(hand,wall,&h)||closestContact(end,wall,&h))return FALSE;
    if(!sweptContact(hand,end,wall,wall,&h)||h.time<.37499f||h.time>.37501f||
       h.normal.x>-.999f||h.depth<.4999f||h.depth>.5001f)return FALSE;
    Touch reverse;
    if(!sweptContact(wall,wall,hand,end,&reverse)||dot(h.normal,reverse.normal)>-.9999f)return FALSE;
    Capsule a={{0,0,.25f},{0,0,.25f},.04f},b=a;
    a.a.x=a.b.x=.08f;
    if(!closestContact(a,wall,&h)||h.depth<.01999f||h.depth>.02001f)return FALSE;
    if(!closestContact(a,a,&h)||dot(h.normal,h.normal)<.99f)return FALSE;
    b.a.x=b.b.x=.8f;
    if(sweptContact(a,b,wall,wall,&h))return FALSE;
    a.b.z=.85f;
    if(!closestContact(wall,a,&h)||h.normal.x>-.999f)return FALSE;
    // One segment pivots around an end, then both move at equal speed.
    hand.a=vec(-.3f,.4f,.5f);hand.b=vec(-.3f,-.2f,.5f);end=hand;end.b.x=.6f;
    if(!sweptContact(hand,end,wall,wall,&h)||h.time<=0||h.time>=1)return FALSE;
    end=hand;end.a.x=end.b.x=.3f;b=wall;b.a.x=b.b.x=.6f;
    return !sweptContact(hand,end,wall,b,&h);
}
