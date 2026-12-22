#include "grip.h"
#include "rigid.h"
#include "team.h"

// Local hand axes are dorsal, distal and radial. In this frame the
// contact surface is always a cylinder, including the transverse grips
// on the crate. The thumb opposes the other digits across that cylinder.
typedef struct {Vec center;float radius;} Grip;
typedef struct {Vec wrist,back,axis,radial;float pull;} Palm;
typedef struct {Vec joint[4];float pad;} Digit;
static Grip gripFor(int kind,int side){
    if(kind==LIFT_CRATE)return (Grip){vec(.293f*side,0,.148f),.014f};
    if(kind==LIFT_BOTTLE)return (Grip){vec(0,0,.103f),.037f};
    return (Grip){vec(0,0,.080f),.038f};
}
static Vec restOffset(Grip g,int kind){
    return vec(g.radius+.016f,kind==LIFT_CRATE?-.082f:-.066f,0);
}
Vec loadWrist(const LoadPose *p,int side){
    Grip g=gripFor(p->kind,side);
    Vec d=restOffset(g,p->kind);
    Vec offset=p->kind==LIFT_CRATE?vec(0,d.y,d.x):vec(side*d.x,d.y,0);
    if(sharedGrip(p)){
        Vec rail=vec(side*RAIL_X,-RAIL_Y,RAIL_Z);
        return add(p->prop,pitchPoint(add(rail,offset),p->pitch));
    }
    Vec target=tip(add(g.center,offset),p->tilt);
    if(side>0)target.z+=.027f*p->slip;
    target.x+=side*.070f*p->recoil;
    target.z+=.076f*p->recoil;
    return add(p->prop,target);
}
static Palm handFrame(const LoadPose *p,int side,Vec wrist,Vec elbow){
    Vec forearm=unit(sub(wrist,elbow));
    float freeAngle=.13f+.31f*forearm.y;
    float tilt=freeAngle+(.5f*PI-freeAngle)*p->reach;
    float roll=p->kind==LIFT_CRATE?.5f*PI*p->reach:0;
    Vec d=vec((float)side,0,0),radial=vec(0,cosine(tilt),sine(tilt));
    Palm h={wrist,add(mul(d,cosine(roll)),mul(radial,sine(roll))),
        vec(0,sine(tilt),-cosine(tilt)),sub(mul(radial,cosine(roll)),mul(d,sine(roll)))};
    // Per-hand force controls pad compression and tendon definition even
    // when the fingers have already closed, e.g. during load transfer.
    float share=p->force*(p->kind==LIFT_CRATE?.5f:1);
    if(p->haul){
        // A sideways acceleration produces a roll moment about the
        // handles, about 26 mm above the centre of mass of the crate.
        float leverage=sharedGrip(p)?(RAIL_Z-.1225f)/(2*RAIL_X):.026f/.586f;
        share+=side*(p->reaction.x*leverage+p->gripBias);
        share=root(share*share+.25f*(p->reaction.x*p->reaction.x+p->reaction.y*p->reaction.y));
    }
    h.pull=clamp(p->grip*(.13f+.87f*root(clamp(share/74,0,1))),0,1);
    if(p->tilt){
        float turnAngle=p->tilt*p->reach;
        h.back=tip(h.back,turnAngle);h.radial=tip(h.radial,turnAngle);
    }
    if(p->pitch){
        h.back=pitchPoint(h.back,p->pitch*p->reach);
        h.axis=pitchPoint(h.axis,p->pitch*p->reach);
    }
    return h;
}
static Vec point(const Palm *h,Vec local){
    return add(h->wrist,add(mul(h->back,local.x),add(mul(h->axis,local.y),mul(h->radial,local.z))));
}
// A flexor cannot drive a phalanx past the tangent from its proximal
// joint to the object plus the finger pad. A stopped joint leaves more
// flexor travel for the next hinge. Segment lengths remain invariant.
static Vec hinge(Vec at,Vec prior,float angle,float clearance,float *spare){
    float c=cosine(angle),s=sine(angle);
    Vec next=vec(c*prior.x-s*prior.y,s*prior.x+c*prior.y,0);
    Vec radial=unit(at);
    float u=clamp(clearance/root(dot(at,at)),0,1),v=root(1-u*u);
    Vec normal=vec(u*radial.x-v*radial.y,u*radial.y+v*radial.x,0);
    float excess=-dot(normal,next);
    *spare=clamp(excess,0,.70f);
    return excess>0?vec(-normal.y,normal.x,0):next;
}
// Thumb metacarpal + two phalanges, then three phalanges per finger.
static const float lengths[5][3]={
    {.035f,.028f,.023f},{.038f,.023f,.018f},{.042f,.026f,.019f},
    {.039f,.024f,.018f},{.031f,.018f,.016f}
};
static const Vec baseJoint[5]={
    {-.006f,.024f,.021f},{-.0035f,.073f,.027f},{-.0045f,.077f,.009f},
    {-.0045f,.073f,-.009f},{-.0035f,.066f,-.026f}
};
static const float padScale[]={1,.89f,.79f};
static Digit flexDigit(const Palm *h,const LoadPose *p,Grip g,int i){
    static const float radii[]={.0112f,.0092f,.0096f,.009f,.0081f};
    static const float pulley[]={.010f,.007f,.0045f};
    static const float travel[]={.012f,.0116f,.0047f};
    static const float thumb[]={.013f,.007f,.005f};
    static const float rest[]={.072f,.25f,.14f};
    Digit d={{baseJoint[i]},radii[i]*(1-.08f*h->pull)};
    float sign=i?1.f:-1.f;
    Vec at=add(d.joint[0],restOffset(g,p->kind));
    at.y*=sign;at.z=0;
    Vec axis=vec(0,1,0);
    float spare=0,curl=0;
    for(int j=0;j<3;j++){
        float feed=p->grip*(i?travel[j]:thumb[j]);
        float angle=(feed+spare)/pulley[j];
        angle=clamp(angle,0,j==1?1.68f:1.21f);
        if(!i&&!j)angle+=.79f;
        axis=hinge(at,axis,angle,g.radius+d.pad*padScale[j],&spare);
        spare*=.48f*pulley[j];
        float fan=i?0:p->kind==LIFT_CRATE?(j?.105f:.59f):(j?-.11f:.37f);
        Vec contact=unit(vec(axis.x,sign*axis.y,fan));
        at=add(at,mul(axis,lengths[i][j]*root(1-contact.z*contact.z)));
        curl+=rest[j]*(1+.10f*i);
        Vec relaxed=i?vec(-sine(curl),cosine(curl),.048f*(2.5f-i)):
            vec(-.43f-.18f*j,.69f,.58f-.32f*j);
        Vec dir=unit(mixV(unit(relaxed),contact,p->reach));
        d.joint[j+1]=add(d.joint[j],mul(dir,lengths[i][j]));
    }
    for(int j=0;j<4;j++)d.joint[j]=point(h,d.joint[j]);
    return d;
}
// One skin spans the hand. Extensor ridges on the dorsum fan from
// the wrist towards the actual knuckles and rise as tension increases.
static void palmSkin(Rig *r,const Palm *h,Vec elbow,U32 skin){
    static const float profile[][3]={
        {-.016f,.023f,.019f},{0,.025f,.020f},{.022f,.034f,.019f},
        {.045f,.037f,.016f},{.059f,.038f,.014f},{.070f,.035f,.012f},{.078f,.023f,.003f}
    };
    int sides=r->detail==2?32:20;
    Vertex prev[33];
    for(int j=0;j<COUNT(profile);j++){
        float y=profile[j][0],w=profile[j][1],depth=profile[j][2];
        Vec center=j?point(h,vec(-.0035f*y/.078f,y,0)):
            add(h->wrist,mul(unit(sub(elbow,h->wrist)),.016f));
        Vertex last={0},diag={0};
        for(int k=0;k<=sides;k++){
            float angle=k*(2*PI/sides),c=cosine(angle),s=sine(angle);
            float ridge=0,gradient=0,crease=0;
            if(j>=1&&j<=5&&c>0){
                for(int i=1;i<=4;i++){
                    float lateral=baseJoint[i].z*(.48f+.52f*y/.074f);
                    float t=(s*w-lateral)/.007f;
                    float u=clamp(1-t*t,0,1);
                    float height=(.0009f+.0016f*h->pull+(j==5?.0015f:0))*c;
                    ridge+=height*u*u;
                    gradient+=height*(-4*t*u)/.007f;
                    crease+=u;
                }
            }
            Vec p=add(center,add(mul(h->radial,s*w),mul(h->back,c*depth+ridge)));
            Vec n=add(mul(h->radial,s*depth/w-gradient),mul(h->back,c));
            n=add(n,mul(h->axis,j==6?.92f:.10f));
            Vertex v=sample(r,p,n,s*w*1.8f,y*1.8f);
            float occlusion=j<=1?.12f:j==6?.16f:.025f;
            occlusion+=(j>=3?.12f:.035f)*clamp(c-crease,0,1);
            v.bounce-=occlusion;
            if(j&&k){
                U32 tone=j==5?mixColor(skin,0x9f543e,39)|SKIN:skin;
                emit(r,diag,prev[k],v,tone,PORE);
                emit(r,diag,v,last,tone,PORE);
            }
            if(j)diag=prev[k];
            prev[k]=last=v;
        }
    }
}
static Vec tendonSide(const Palm *h,Vec tangent,int i){
    Vec outward=sub(mul(h->back,dot(tangent,h->axis)),mul(h->axis,dot(tangent,h->back)));
    if(!i)outward=sub(mul(h->radial,.65f),outward);
    return unit(sub(outward,mul(tangent,dot(tangent,outward))));
}
static Vec tangentAt(const Digit *d,int j){
    return unit(sub(d->joint[minI(j+1,3)],d->joint[maxI(0,j-1)]));
}
static void fingerSkin(Rig *r,const Palm *h,const Digit *d,int i,U32 skin,float compression){
    // Rings on either side of a hinge avoid an open seam at full flexion.
    static const float along[]={0,.43f,.81f,1,1.23f,1.65f,2,2.37f,2.83f,3,3.23f,3.34f};
    static const float width[]={1.13f,.96f,.91f,1.04f,.92f,.83f,.88f,.80f,.78f,.74f,.54f,.025f};
    float thickness=digitThickness(compression);
    int sides=r->detail==2?10:7;
    Vertex prev[11];
    for(int k=0;k<COUNT(along);k++){
        int j=minI((int)along[k],2);
        float t=along[k]-j;
        Vec center=mixV(d->joint[j],d->joint[j+1],t);
        Vec tangent=unit(mixV(tangentAt(d,j),tangentAt(d,j+1),clamp(t,0,1)));
        Vec ext=tendonSide(h,tangent,i),wide=cross(tangent,ext);
        Vertex last={0},diag={0};
        for(int n=0;n<=sides;n++){
            float a=2*PI*(n+.5f)/sides;
            // Preserve the ring area while flattening the finger pad.
            Vec radial=add(mul(ext,cosine(a)*thickness),mul(wide,sine(a)/thickness));
            Vec at=add(center,mul(radial,d->pad*width[k]));
            if(r->load.protect.plant&&at.z<0)at.z=0;
            Vec perpendicular=add(mul(ext,cosine(a)/thickness),mul(wide,sine(a)*thickness));
            Vec normal=add(perpendicular,mul(tangent,k>9?(float)(k-9):k==2?-.18f:k==4?.22f:.07f));
            Vertex v=sample(r,at,normal,a*.019f,along[k]*.047f);
            float fold=k==2||k==6?.075f:k==0?.15f:.01f;
            v.bounce-=fold+.105f*sine(a)*sine(a);
            if(k&&n){
                BOOL nail=k>=8&&k<=10&&cosine(a-PI/sides)>.73f;
                int flush=k==3||k==4||k==7?43:10;
                U32 tone=mixColor(skin,nail?0xffdfd3:0xad5344,nail?97:flush)|SKIN;
                emit(r,diag,prev[n],v,tone,PORE);
                emit(r,diag,v,last,tone,PORE);
            }
            if(k)diag=prev[n];
            prev[n]=last=v;
        }
    }
}
// Start the sweep inside the palm so a curved sleeve cannot open a
// seam at the knuckle. Preserve the phalangeal folds and nail cap.
void braceDigit(Rig *r,int finger,Vec axis,Vec radial,Vec inward,Vec rootJoint,Vec p,Vec q,Vec tip,U32 skin,float compression){
    Palm h={.axis=axis,.radial=radial,.back=mul(inward,-1)};
    Digit d={{rootJoint,p,q,tip},finger==0?.0114f:finger==4?.0084f:.0096f};
    fingerSkin(r,&h,&d,finger,skin,compression);
}
// Route the flexor and extensor over opposite sides of each hinge.
// Both tendons share the movie's joint centres, including the thumb.
static void fingerBones(Rig *r,const Palm *h,const Digit *d,Vec elbow,int i){
    const U32 ivory=0xeddcb7;
    Vec base=point(h,vec(0,.009f,baseJoint[i].z*.46f));
    rod(r,base,d->joint[0],.006f,.005f,ivory,SOLID,7);
    for(int j=0;j<3;j++){
        Vec start=d->joint[j];
        float size=.006f*padScale[j];
        oval(r,start,vec(size,size,size),0xd8c69f,SOLID,7,4);
        rod(r,start,d->joint[j+1],.76f*size,.62f*size,ivory,SOLID,7);
    }
    for(int side=-1;side<=1;side+=2){
        float tension=side<0?h->pull:1-h->pull;
        float radius=.00095f+.00064f*tension;
        Vec wrist=point(h,vec(.012f*side,0,baseJoint[i].z*.4f));
        Vec start=mixV(wrist,elbow,.34f);
        U32 color=side<0?0xe59c75:0xf1d5aa;
        rod(r,start,wrist,.0023f,radius,color,SOLID,6);
        start=wrist;
        for(int j=0;j<4;j++){
            Vec path=tendonSide(h,tangentAt(d,j),i);
            Vec at=add(d->joint[j],mul(path,side*(.0076f-.001f*j)));
            rod(r,start,at,radius,radius,color,SOLID,6);
            start=at;
        }
    }
}
void loadHand(Rig *r,int side,Vec wrist,Vec elbow,int bones,U32 skin){
    LoadPose load=r->load;
    if(side>0)load.grip*=1-.68f*load.slip;
    // The unoccupied hand relaxes as it clears the rail.
    if(load.protect.side){
        BOOL busy=side==load.protect.side?load.protect.down:teamAssisted(&load.track->team);
        float rest=busy?STAND_UP_TIME:.16f;
        load.reach*=1-.49f*clamp((load.protect.age-rest)/.65f,0,1);
    }
    Palm h=handFrame(&load,side,wrist,elbow);
    Grip g=gripFor(r->load.kind,side);
    skin=mixColor(skin,0x562919,49)|SKIN;
    if(!bones)palmSkin(r,&h,elbow,skin);
    for(int i=0;i<5;i++){
        Digit d=flexDigit(&h,&load,g,i);
        if(bones)fingerBones(r,&h,&d,elbow,i);
        else fingerSkin(r,&h,&d,i,skin,0);
    }
}

// A revolved section can double back down the inside of the empty cup.
// Its wall and floor have separate normals from the rolled rim.
typedef struct {float radius,height;U32 color;} VesselRing;
static void vessel(Rig *r,const VesselRing *path,int count){
    int sides=r->detail==2?28:16;
    Vertex prev[29];
    for(int i=0;i<count;i++){
        VesselRing a=path[maxI(0,i-1)],b=path[minI(i+1,count-1)],q=path[i];
        Vertex diag={0},last={0};
        for(int k=0;k<=sides;k++){
            float t=k*(2*PI/sides),x=cosine(t),y=sine(t);
            Vec n=vec(x*(b.height-a.height),y*(b.height-a.height),a.radius-b.radius);
            Vec p=add(r->load.prop,vec(x*q.radius,y*q.radius,q.height));
            Vertex v=sample(r,p,n,0,0);
            if(i&&k){
                emit(r,diag,prev[k],v,q.color,SOLID);
                emit(r,diag,v,last,q.color,SOLID);
            }
            if(i)diag=prev[k];
            prev[k]=last=v;
        }
    }
}
static void tumbler(Rig *r){
    float radius=gripFor(LIFT_CUP,1).radius;
    const VesselRing cup[]={
        {0,.003f,0},{.029f,0,0x917961},{.033f,.001f,0x977c60},{.037f,.007f,0x427874},
        {radius,.017f,0x527d78},{radius,.026f,0x326d68},{radius,.116f,0xe9dabe},
        {.039f,.119f,0x38736d},{.038f,.121f,0xf8e9cd},{.035f,.121f,0xffefd2},
        {.034f,.118f,0xdfd2b9},{.034f,.026f,0xab9074},{.030f,.011f,0x826a51},{0,.010f,0x6d5742}
    };
    vessel(r,cup,COUNT(cup));
}
static void waterBottle(Rig *r){
    float radius=gripFor(LIFT_BOTTLE,1).radius;
    const VesselRing water[]={
        {0,.004f,0},{.032f,0,0x3f748d},{.039f,.005f,0x59a1bb},{.040f,.014f,0x89c7d0},
        {.039f,.028f,0x4a91b9},{.040f,.031f,0x80c2d9},{.039f,.035f,0x599fc6},
        {.040f,.049f,0x468eba},{radius,.057f,0x91cddd},{radius,.151f,0x60acca|METAL},
        {.040f,.156f,0x8fceda},{.040f,.161f,0x2a708b},{.040f,.185f,0xc0e1e3},
        {.040f,.195f,0x1f7396},{.040f,.211f,0xe9ebd7},{.040f,.215f,0x197399},
        {.040f,.228f,0x60a6c0},{.037f,.237f,0x75bfda},{.021f,.251f,0x98d3dd|METAL},
        {.016f,.258f,0xb9dbe1},{.016f,.266f,0x90b8c2},{.018f,.267f,0xd5e8e5},
        {.018f,.271f,0x174970},{.018f,.285f,0x1b668b},{.016f,.287f,0x2f6d89},{0,.287f,0x4988a4}
    };
    vessel(r,water,COUNT(water));
}
static void crate(Rig *r){
    Vec c=r->load.prop;
    const U32 steel=0x4e5756|METAL,brass=0xab8551|METAL;
    box(r,add(c,vec(0,0,.12f)),vec(.444f,.291f,.226f),0x644329,WOOD);
    for(int j=0;j<4;j++){
        float y=.0375f*(2*j-3);
        box(r,add(c,vec(0,y,.237f)),vec(.457f,.074f,.016f),j%2?0xb48049:0xb98852,WOOD);
    }
    for(int side=-1;side<=1;side+=2){
        for(int j=0;j<4;j++){
            float z=.028f+.055f*j;
            U32 plank=j%2?0xa37143:0xb68552;
            box(r,add(c,vec(0,.145f*side,z)),vec(.448f,.010f,.053f),plank,WOOD);
            box(r,add(c,vec(.226f*side,0,z)),vec(.008f,.28f,.053f),plank,WOOD);
        }
        for(int corner=-1;corner<=1;corner+=2){
            Vec base=add(c,vec(.215f*corner,.142f*side,0));
            box(r,add(base,vec(0,0,.1225f)),vec(.032f,.020f,.245f),steel,SOLID);
            for(int j=0;j<2;j++){
                Vec p=add(base,vec(0,.010f*side,.020f+.201f*j));
                oval(r,p,vec(.004f,.002f,.004f),brass,SOLID,7,4);
            }
        }
        box(r,add(c,vec(0,.147f*side,.208f)),vec(.044f,.012f,.057f),steel,SOLID);
        box(r,add(c,vec(0,.154f*side,.209f)),vec(.023f,.009f,.038f),brass,SOLID);
        Grip g=gripFor(LIFT_CRATE,side);
        Vec grip=add(c,g.center);
        Vec inner=add(grip,vec(-.064f*side,0,0)),outer=add(grip,vec(.063f*side,0,0));
        Vec brace=add(outer,vec(0,.075f,0));
        box(r,add(inner,vec(0,.035f,0)),vec(.012f,.133f,.058f),steel,SOLID);
        rod(r,add(inner,vec(0,.075f,0)),brace,.011f,.009f,steel,SOLID,10);
        rod(r,brace,outer,.009f,.009f,steel,SOLID,10);
        rod(r,inner,outer,.009f,.009f,steel,SOLID,10);
        Vec dx=vec(.055f,0,0);
        rod(r,sub(grip,dx),add(grip,dx),g.radius,g.radius,0x38291f,LEATHER,14);
    }
}
// Broad steel feet keep the near edge clear in profile, so the actor's
// knee compression and floor contact remain visible through the lift.
static void worktable(Rig *r){
    const U32 steel=0x424b4b|METAL;
    box(r,vec(0,.59f,.786f),vec(.916f,.50f,.028f),0xa97a51,WOOD);
    box(r,vec(0,.59f,.770f),vec(.914f,.498f,.004f),0x522f1d,SOLID);
    box(r,vec(0,.59f,.763f),vec(.907f,.493f,.010f),0x986034,WOOD);
    box(r,vec(0,.59f,.746f),vec(.841f,.448f,.024f),0x493327,WOOD);
    for(int side=-1;side<=1;side+=2){
        float x=side*.353f;
        Vec top=vec(x,.626f,.743f),base=vec(x,.626f,.018f);
        rod(r,base,top,.030f,.026f,steel,SOLID,16);
        rod(r,base,add(base,vec(0,0,.059f)),.034f,.034f,0x313432|METAL,SOLID,16);
        rod(r,sub(top,vec(0,0,.052f)),top,.030f,.034f,steel,SOLID,16);
        box(r,vec(x,.599f,.018f),vec(.070f,.381f,.024f),steel,SOLID);
        for(int end=-1;end<=1;end+=2){
            Vec pad=vec(x,.599f+.1905f*end,0);
            rod(r,pad,add(pad,vec(0,0,.008f)),.027f,.027f,0x241d19,SOLID,12);
            rod(r,add(pad,vec(0,0,.006f)),add(pad,vec(0,0,.030f)),.035f,.035f,steel,SOLID,16);
        }
    }
}
void sceneProp(Rig *r,int type){
    // Object dimensions describe collision bounds. Both meshes are
    // already authored in metres. The bench pivot is the footprint centre.
    r->scale=vec(1,1,1);
    if(type==WORKBENCH){
        r->origin=world(r,vec(0,-.59f,0));
        worktable(r);
    }else{
        crate(r);
        // Permanent front and rear rails for two facing actors. Each
        // leather sleeve has the exact axis used by the digit solver.
        for(int j=-1;j<=1;j+=2){
            Vec rail=vec(0,j*RAIL_Y,RAIL_Z);
            U32 metal=0x505957|METAL;
            Vec span=vec(RAIL_X+.06f,0,0);
            rod(r,sub(rail,span),add(rail,span),.010f,.010f,metal,SOLID,12);
            for(int k=-1;k<=1;k+=2){
                Vec end=add(rail,mul(span,(float)k)),anchor=vec(end.x,.151f*j,end.z);
                box(r,anchor,vec(.034f,.012f,.052f),metal,SOLID);
                rod(r,anchor,end,.013f,.010f,metal,SOLID,10);
                Vec g=add(rail,vec(RAIL_X*k,0,0)),dx=vec(.051f,0,0);
                rod(r,sub(g,dx),add(g,dx),.014f,.014f,0x4c2e1d,LEATHER,14);
            }
        }
    }
}
void loadProps(Rig *r){
    if(!r->load.kind)return;
    BOOL saved=r->person;
    r->person=FALSE;
    worktable(r);
    if(r->load.kind==LIFT_CRATE)crate(r);
    else if(r->load.kind==LIFT_BOTTLE)waterBottle(r);
    else tumbler(r);
    r->person=saved;
}
// Closest point on the finite phalanx, measured perpendicular to the
// actual vessel or handle axis rather than the animated palm axes.
static float gapAt(const LoadPose *p,Grip g,Digit d,int j){
    if(sharedGrip(p))g.center=pitchPoint(vec(g.center.x>0?RAIL_X:-RAIL_X,-RAIL_Y,RAIL_Z),p->pitch);
    Vec a=sub(d.joint[j],add(p->prop,g.center)),v=sub(d.joint[j+1],d.joint[j]);
    if(p->kind==LIFT_CRATE)a.x=v.x=0;
    else a.z=v.z=0;
    float t=clamp(-dot(a,v)/dot(v,v),0,1);
    Vec separation=add(a,mul(v,t));
    return root(dot(separation,separation))-g.radius-d.pad*padScale[j];
}
// Probe the actual IK result against the finite near or far rail, not
// a reference hand. The five pads must close without crossing the core.
BOOL teamContact(const LoadPose *p,int side,Vec wrist,Vec elbow){
    Grip g=gripFor(p->kind,side);
    Palm h=handFrame(p,side,wrist,elbow);
    for(int i=0;i<5;i++){
        Digit d=flexDigit(&h,p,g,i);
        for(int j=0;j<3;j++){
            float gap=gapAt(p,g,d,j);
            if(gap<-.00005f||(j==2&&p->grip>.9999f&&gap>.0006f))return FALSE;
            float along=d.joint[j+1].x-p->prop.x-RAIL_X*side;
            if(along<-.051f||along>.051f)return FALSE;
        }
    }
    return TRUE;
}
int gripTests(void){
    float previousPull=0;
    for(int kind=LIFT_CUP;kind<=LIFT_CRATE;kind++){
        float peak=0;
        for(int side=kind==LIFT_CRATE?-1:1;side<=1;side+=2){
            Grip g=gripFor(kind,side);
            for(int k=0;k<=120;k++){
                LoadPose p=sampleLoad(kind,k/120.f,5);
                Vec wrist=loadWrist(&p,side);
                Palm h=handFrame(&p,side,wrist,vec(.24f*side,0,1));
                if(h.pull>peak)peak=h.pull;
                for(int i=0;i<5;i++){
                    Digit d=flexDigit(&h,&p,g,i);
                    for(int j=0;j<3;j++){
                        Vec v=sub(d.joint[j+1],d.joint[j]);
                        float e=root(dot(v,v))-lengths[i][j];
                        if(!(e*e<1e-11f))return FALSE;
                        if(p.reach==1){
                            float gap=gapAt(&p,g,d,j);
                            if(!(gap>=-.00002f))return FALSE;
                            if(j==2&&p.grip==1&&gap>.0005f)return FALSE;
                            if(j==2&&p.grip==0&&gap<.008f)return FALSE;
                        }
                    }
                }
            }
        }
        if(peak<=previousPull)return FALSE;
        previousPull=peak;
    }
    return TRUE;
}
