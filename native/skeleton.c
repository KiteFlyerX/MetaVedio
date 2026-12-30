#include "anatomy.h"
#include "soft.h"

// Local dimensions in millimetres, with a separate origin for each
// selectable part. Only the final position is converted to metres.
enum {
    IVORY=0xeddcb7, JOINT=0xd8c69f, CARTILAGE=0xaec5c5,
    FASCIA=0xeab99e, RED=0xae493d, DARK_RED=0x80342f, LIGHT_RED=0xbe5944
};
typedef struct {Vec p;float w,d,twist;} Ring;
static Vec metres(Vec p){return mul(p,.001f);}
static Ring ring(Vec p,float w,float d){return (Ring){p,w,d};}
static void bulge(Rig *r,Vec p,float x,float y,float z,U32 c){
    oval(r,metres(p),metres(vec(x,y,z)),c,SOLID,10,6);
}
static void pin(Rig *r,Vec a,Vec b,float w,float d,U32 c){
    rod(r,metres(a),metres(b),w*.001f,d*.001f,c,SOLID,7);
}
// Parallel transport keeps the small axis of a flattened rib normal
// to the wall, even around its posterior angle. Normals also include
// the longitudinal gradient of the elliptical section.
static void sweep(Rig *r,const Ring *path,int n,Vec wide,int sides,U32 color,BOOL fibre){
    Vertex prev[33];
    if(sides<3||sides>=COUNT(prev))return;
    for(int j=0;j<n;j++){
        Ring a=path[maxI(0,j-1)],b=path[minI(n-1,j+1)],q=path[j];
        Vec chord=sub(b.p,a.p),axis=unit(chord);
        float length=root(dot(chord,chord));
        wide=sub(wide,mul(axis,dot(axis,wide)));
        if(dot(wide,wide)<.0001f)wide=cross(axis,vec(0,1,0));
        wide=unit(wide);
        Vec thin=cross(axis,wide);
        Vertex last={0},diagonal={0};
        for(int i=0;i<=sides;i++){
            float angle=2*PI*i/sides+q.twist,u=cosine(angle),v=sine(angle);
            Vec p=add(q.p,add(mul(wide,q.w*u),mul(thin,q.d*v)));
            Vec radial=add(mul(wide,u/q.w),mul(thin,v/q.d));
            float slope=((b.w-a.w)*u*u/q.w+(b.d-a.d)*v*v/q.d)/length;
            // Preserve the longitudinal coordinate on solid muscle
            // fibres. The shoulder solver uses it before normal welding.
            Vertex here=sample(r,metres(p),sub(radial,mul(axis,slope)),0,fibre?(float)j/(n-1):0);
            if(i&&j){
                U32 c=color;
                if(fibre){
                    float grain=cosine(17.4f*i+q.p.z*.009f);
                    c=mixColor(color,0x612128,(int)(17+14*grain));
                    if(j==1||j==n-1)c=mixColor(c,FASCIA,145);
                    else if(j==2||j==n-2)c=mixColor(c,FASCIA,50);
                }else if(color==IVORY&&(j==1||j==n-1))c=JOINT;
                emit(r,diagonal,prev[i],here,c,SOLID);
                emit(r,diagonal,here,last,c,SOLID);
            }
            if(j)diagonal=prev[i];
            prev[i]=here;last=here;
        }
    }
}
static Vec lateral(Vec a,Vec b){
    Vec t=unit(sub(b,a));
    return t.x*t.x>.8f?vec(0,0,1):vec(1,0,0);
}
typedef struct {
    const StudyPose *pose;
    int group;
    float side;
    Vec midDelta,endDelta;
    int route; // one-based MuscleBank index, zero for local bundles
} Bundle;
static Vec centreline(Vec a,Vec mid,Vec b,float t){
    return add(mixV(a,b,t),mul(sub(mid,mixV(a,b,.5f)),4*t*(1-t)));
}
static void muscleBelly(Rig *r,Vec a,Vec mid,Vec b,float width,float depth,U32 color,
    const Shoulder *joint,float anterior,const Bundle *bundle){
    // Independent origin/insertion tendons and a curved belly.
    static const float profile[]={.025f,.085f,.34f,.61f,.84f,.96f,1,.95f,.81f,.62f,.37f,.11f,.025f};
    Ring path[COUNT(profile)];
    if(bundle&&bundle->pose&&(r->load.kind||bundle->pose->motion.driven||bundle->pose->hasField)){
        int group=bundle->group;
        BOOL leg=group==LEG_MUSCLE;
        int region=leg?(mid.z>531?SOFT_THIGH:SOFT_CALF):
            group==ARM_MUSCLE?(mid.z>1086?SOFT_UPPER:SOFT_FOREARM):
            group==NECK_MUSCLE?SOFT_TRAP:SOFT_COAT;
        const FibreLayer *deep=&bundle->pose->field.side[bundle->side>0][region].muscle;
        float drive=recruitment(&r->load,region,bundle->side);
        if((bundle->pose->motion.driven||bundle->pose->motion.recruited)&&region<=SOFT_CALF){
            MusclePair pair=bundle->pose->motion.limb[bundle->side>0][region];
            drive=mid.y<0?pair.back:pair.front;
        if(bundle->route){
            const TensilePath *muscle=bundle->pose->field.bank[bundle->side>0].path+bundle->route-1;
            if(muscle->length>0)drive=muscle->belly;
        }
        }
        if(bundle->pose->trunk.drop&&region<=SOFT_CALF){
            const DropSample *f=bundle->pose->trunk.drop->sample;
            const JointDrive *pair=&f->joint[!leg][bundle->side>0];
            int extensor=leg?mid.y>=0:mid.y<0;
            float shorten=clamp(pair->shortening[extensor]*5,0,1);
            float active=.66f*pair->activation[extensor]+.34f*shorten;
            drive=region==SOFT_UPPER||region==SOFT_THIGH?active:.55f*active+.45f*drive;
        }
        if(joint)drive=clamp(.70f*drive+.30f*joint->activation*(1+anterior*.25f),0,1);
        if((leg||group==ARM_MUSCLE)&&mid.y<0&&!joint&&!bundle->pose->trunk.drop&&!bundle->pose->motion.recruited)drive*=.6f;
        if(region>SOFT_CALF)drive=clamp(drive+46*deep->pull.z,0,1);
        Vec rest[COUNT(profile)],posed[COUNT(profile)];
        float radius[COUNT(profile)];
        Vec axis=unit(sub(b,a)),forward=unit(cross(lateral(a,b),axis)),across=cross(axis,forward);
        for(int i=0;i<COUNT(profile);i++){
            float t=(float)i/(COUNT(profile)-1),u=fibreStation(drive,t);
            rest[i]=centreline(a,sub(mid,bundle->midDelta),sub(b,bundle->endDelta),t);
            Vec p=centreline(a,mid,b,u);
            // Each anatomical path has its own local frame. Transverse
            // bow and longitudinal slip leave both tendons attached.
            Vec drift=fibreOffset(deep,t,0,mid.y<0?-1.f:1.f,0);
            p=add(p,add(mul(across,1000*drift.x),add(mul(forward,1000*drift.y),mul(axis,1000*drift.z))));
            if(leg||group==ARM_MUSCLE){
                BOOL longHead=bundle->route==LONG_BICEPS+1||bundle->route==LONG_TRICEPS+1;
                p=bundlePoint(bundle->pose,joint?6:longHead?7:5,bundle->side,leg,p,u);
            }
            posed[i]=p;
        }
        balanceVolume(rest,posed,profile,radius,COUNT(profile));
        for(int i=0;i<COUNT(profile);i++){
            path[i]=ring(posed[i],width*radius[i],depth*radius[i]);
            float t=(float)i/(COUNT(profile)-1);
            path[i].twist=deep->twist*16*t*t*(1-t)*(1-t);
        }
        sweep(r,path,COUNT(path),lateral(posed[0],posed[COUNT(posed)-1]),10,color,TRUE);
        return;
    }
    for(int i=0;i<COUNT(profile);i++){
        float t=(float)i/(COUNT(profile)-1);
        Vec p=centreline(a,mid,b,t);
        // The deltoid inserts about halfway down the humerus. Match
        // the same contraction profile as the sleeve around this arm.
        float scale=profile[i]*(joint?deltoidScale(joint,.48f*t,anterior):1);
        path[i]=ring(p,width*scale,depth*scale);
    }
    sweep(r,path,COUNT(path),lateral(a,b),10,color,TRUE);
}
static void belly(Rig *r,Vec a,Vec mid,Vec b,float width,float depth,U32 color){
    muscleBelly(r,a,mid,b,width,depth,color,NULL,0,NULL);
}
static void contract(Rig *r,const Bundle *bundle,Vec a,Vec mid,Vec b,float width,float depth,U32 color){
    muscleBelly(r,a,mid,b,width,depth,color,NULL,0,bundle);
}
static void linkedBelly(Rig *r,Bundle b,int channel,Vec a,Vec middle,Vec end,float w,float d,U32 color){
    b.route=channel+1;
    contract(r,&b,a,middle,end,w,d,color);
}
static void shaft(Rig *r,Vec a,Vec b,float proximal,float stem,float distal,float bow){
    static const float stations[]={0,.024f,.066f,.16f,.37f,.62f,.80f,.91f,.967f,.99f,1};
    float size[]={.5f,.78f*proximal,proximal,stem*1.32f,stem,stem*.93f,stem*1.14f,
        .83f*distal,distal,.68f*distal,.5f};
    Ring p[COUNT(stations)];
    for(int i=0;i<COUNT(stations);i++){
        float t=stations[i];
        Vec at=mixV(a,b,t);at.y+=4*bow*t*(1-t);
        p[i]=ring(at,size[i],(.83f+.12f*sine(PI*t))*size[i]);
    }
    sweep(r,p,COUNT(p),lateral(a,b),12,IVORY,FALSE);
}
// A segmented S-curve. Vertebra 0 is L5, 16 is T1, 23 the atlas.
static Vec spinePoint(int k){
    float z=1000*vertebraHeight(k);
    float y=-55+18*cosine(.31f*(k-2))+18*clamp((k-15)/8.f,0,1);
    return vec(0,y,z);
}
static void column(Rig *r){
    for(int j=0;j<VERTEBRAE;j++){
        float k=(float)j,scale=1-.4f*k/23;
        Vec p=spinePoint(j),next=spinePoint(j+1);
        float h=(next.z-p.z)*.43f,w=24*scale;
        Ring body[]={
            ring(add(p,vec(0,0,-h)),1,1),ring(add(p,vec(0,0,-h*.91f)),w,w*.79f),
            ring(p,w*.84f,w*.70f),ring(add(p,vec(0,0,h*.91f)),w,w*.79f),
            ring(add(p,vec(0,0,h)),1,1)
        };
        sweep(r,body,COUNT(body),vec(1,0,0),10,IVORY,FALSE);
        if(j<23)bulge(r,mixV(p,next,.5f),w*.87f,w*.72f,4.3f*scale,CARTILAGE);
        else for(int side=-1;side<=1;side+=2){
            Vec top=add(p,vec(side*11.f,9,16));
            pin(r,p,top,9,11,IVORY);
            bulge(r,top,9,13,7,JOINT);
        }
        for(int i=-1;i<=1;i+=2){
            Vec q=add(p,vec(i*w*.62f,-w*.85f,0));
            pin(r,add(p,vec(i*w*.57f,0,0)),q,w*.39f,w*.36f,IVORY);
            pin(r,q,add(p,vec(i*w*1.8f,-w*.89f,3)),w*.35f,w*.18f,JOINT);
        }
        pin(r,add(p,vec(0,-w*.33f,0)),add(p,vec(0,-w*2.45f,j<5?-6.f:-13.f)),
            11*scale,5*scale,IVORY);
    }
}
static Vec shoulderPoint(const Shoulder *joint,float side,Vec rest){
    return mul(scapulaPoint(joint,side,metres(rest)),1000);
}
static void girdle(Rig *r,float s,const Anatomy *body){
    const Shoulder *q=body->shoulder+(s>0);
    // The medial end is seated on the manubrium. Distribute the
    // lateral excursion along the S curve, with a shared distal joint
    // for the acromion, distal clavicle and deltoid origins.
    Vec acromion=shoulderPoint(q,s,vec(s*171,10,1411));
    Vec distal=shoulderPoint(q,s,vec(147*s,32,1415));
    Vec shift=sub(distal,vec(147*s,32,1415));
    float lift=body->sternumLift;
    Ring clavicle[]={
        ring(vec(13*s,86+lift,1380+2*body->breath),10,10),
        ring(add(vec(55*s,85+.68f*lift,1394),mul(shift,.31f)),8,8),
        ring(add(vec(103*s,58+.31f*lift,1405),mul(shift,.68f)),7,7),
        ring(distal,9,7),ring(acromion,12,10)
    };
    sweep(r,clavicle,COUNT(clavicle),vec(0,0,1),9,IVORY,FALSE);
    Ring blade[]={
        ring(vec(s*85,-98,1224),2,2),ring(vec(s*94,-97,1275),29,6),
        ring(vec(s*101,-86,1330),46,8),ring(vec(s*106,-69,1370),55,11),
        ring(vec(s*94,-58,1401),27,5),ring(vec(s*83,-54,1409),1,1)
    };
    Vec edge=shoulderPoint(q,s,vec(s*146,-49,1370));
    for(int i=0;i<COUNT(blade);i++)blade[i].p=shoulderPoint(q,s,blade[i].p);
    sweep(r,blade,COUNT(blade),unit(sub(edge,blade[3].p)),11,IVORY,FALSE);
    Vec ridge=shoulderPoint(q,s,vec(s*144,-64,1386));
    pin(r,shoulderPoint(q,s,vec(s*56,-103,1348)),ridge,6,10,JOINT);
    pin(r,ridge,acromion,12,11,IVORY);
    Vec glenoid=shoulderPoint(q,s,vec(s*158,-22,1381));
    pin(r,ridge,glenoid,12,15,IVORY);
    bulge(r,glenoid,14,28,24,JOINT);
    bulge(r,acromion,12,11,10,JOINT);
}
static void cage(Rig *r,const Anatomy *body){
    float breath=body->breath;
    static const int width[]={66,97,119,136,147,155,156,154,150,142,128,113};
    static const int descent[]={34,47,57,63,69,77,81,87,89,93,89,78};
    float front=100+body->sternumLift;
    Ring breast[]={
        ring(vec(0,front-4,1194+7*breath),3,3),ring(vec(0,front+3,1240+6*breath),16,7),
        ring(vec(0,front,1318+4*breath),13,8),ring(vec(0,front-9,1372+3*breath),25,10),
        ring(vec(0,front-13,1393+2*breath),16,6)
    };
    sweep(r,breast,COUNT(breast),vec(1,0,0),12,IVORY,FALSE);
    for(int i=-1;i<=1;i+=2){
        float s=(float)i;
        for(int j=0;j<12;j++){
            Vec spine=spinePoint(16-j);
            float w=width[j]+body->ribExpansion;
            float d=clamp(.71f*w,72,106)+body->ribExpansion;
            float stop=j<7?3.06f:j<10?2.42f-.1f*(j-7):1.95f-.36f*(j-10);
            Ring ribs[19];
            for(int k=0;k<COUNT(ribs);k++){
                float t=k/18.f,a=.14f+(stop-.14f)*t;
                Vec p=vec(s*w*sine(a),-d*cosine(a),spine.z-descent[j]*t*t*(2-t));
                p.z+=t*breath*(6+.5f*j);
                p.y+=breath*3*t;
                if(k==0)p=add(spine,vec(s*12,-3,0));
                if(k==1)p.y=.67f*p.y+.33f*spine.y;
                if(j<7&&t>.74f){
                    float end=(t-.74f)/.26f;
                    p.y+=(front-11+j*2-p.y)*end*end;
                    p.z+=(12+j*4)*end*end;
                }
                float h=(j>9?6.5f:8.5f)*(.72f+.28f*sine(t*PI));
                ribs[k]=ring(p,h,4.3f);
            }
            int join=j<7?15:19;
            sweep(r,ribs,join,vec(0,0,1),7,IVORY,FALSE);
            if(j<7)sweep(r,ribs+14,5,vec(0,0,1),7,CARTILAGE,FALSE);
            else if(j<10){
                Vec a=ribs[18].p,b=vec(s*(35.f+15*(j-7)),front-5-6*(j-7),1193.f-24*(j-7)+8*breath);
                pin(r,a,b,5.7f,6.3f,CARTILAGE);
            }
        }
        girdle(r,s,body);
    }
}
static void basin(Rig *r){
    Ring sacrum[]={ring(vec(0,-53,848),5,5),ring(vec(0,-77,894),25,13),
        ring(vec(0,-70,942),52,22),ring(vec(0,-53,974),36,16)};
    sweep(r,sacrum,4,vec(1,0,0),12,JOINT,FALSE);
    for(int k=-1;k<=1;k+=2){
        float s=(float)k;
        Ring ilium[]={ring(vec(s*76,0,883),13,10),ring(vec(s*79,-9,928),27,39),
            ring(vec(s*78,-24,952),38,52),ring(vec(s*77,-42,993),62,38),
            ring(vec(s*86,-29,1029),57,26),ring(vec(s*92,-14,1047),38,13),ring(vec(s*95,-10,1050),1,1)};
        sweep(r,ilium,7,vec(s,.85f,0),16,IVORY,FALSE);
        Ring arch[]={ring(vec(s*72,6,930),16,15),ring(vec(s*46,-13,873),18,13),
            ring(vec(s*41,-7,844),15,16),ring(vec(s*24,56,857),10,12),
            ring(vec(s*6,71,883),11,12),ring(vec(s*24,62,905),12,10),ring(vec(s*75,4,925),17,14)};
        sweep(r,arch,7,vec(1,0,0),10,IVORY,FALSE);
        bulge(r,vec(s*92,1,923),22,28,29,JOINT);
    }
}
static Vec mandiblePoint(const Rig *r,Vec p){
    return mul(jawPoint(&r->expression,metres(p)),1000);
}
static Vec condyle(const FacialFrame *face,int j){
    Vec p=face->hinge;
    p.x=face->side[j].temple.x;
    return p;
}
static void skull(Rig *r){
    const FacialFrame *face=r->face;
    studyHead(r);
    float brow=(float)(r->features->eyeZ+r->features->brow);
    float w=face->bone.breadth,depth=face->bone.depth;
    Ring cap[]={ring(vec(0,-21,41),28,36),ring(vec(0,-27,62),42,51),
        ring(vec(0,-32,97),w-12,64),ring(vec(0,-30,brow-8),w-6,72),
        ring(vec(0,-20,brow+8),w-3,83+depth),ring(vec(0,-17,164),w,84+.76f*depth),
        ring(vec(0,-19,190),w-6,76+.55f*depth),ring(vec(0,-18,209),w-21,57+.24f*depth),
        ring(vec(0,-20,220),29,36),ring(vec(0,-21,224),1,1)};
    sweep(r,cap,COUNT(cap),vec(1,0,0),28,IVORY,FALSE);
    Vec lip=face->lip,chin=face->chin;
    float arch=clamp((float)r->features->mouth,21,26);
    bulge(r,add(lip,vec(0,-25,14)),arch+4,13,13,IVORY);
    for(int j=0;j<2;j++){
        const FaceSide *s=face->side+j;
        float k=j?1.f:-1.f;
        Ring orbit[25];
        const CranialSide *b=face->bone.side+j;
        for(int i=0;i<COUNT(orbit);i++){
            float a=2*PI*i/(COUNT(orbit)-1),u=cosine(a),v=sine(a);
            Vec p=orbitalRim(b,u,v);
            orbit[i]=ring(p,5+v,4.3f+.7f*v);
        }
        sweep(r,orbit,COUNT(orbit),vec(0,1,0),9,IVORY,FALSE);
        Vec cheek=add(s->malar,vec(-k,-6,0));
        bulge(r,cheek,13,11,12,IVORY);
        Vec join=condyle(face,j);
        pin(r,add(join,vec(0,0,8)),b->arch,5,6,JOINT);
        pin(r,b->arch,cheek,6,8,IVORY);
        Vec buttress=add(b->maxilla,vec(0,-7,-6));
        pin(r,cheek,buttress,10,8,IVORY);
        pin(r,buttress,add(lip,vec(k*arch,-25,11)),7,8,IVORY);
        Vec bridge=add(face->nasal,vec(6*k,-8,0));
        pin(r,b->medial,bridge,5,4,IVORY);
        pin(r,bridge,buttress,3,7,IVORY);
        Vec front=add(chin,vec(0,-4,0));
        Vec side=b->body;
        Ring jaw[]={ring(join,7,9),ring(mixV(join,s->angle,.5f),6,14),
            ring(s->angle,8,13),ring(mixV(s->angle,side,.62f),7,11),
            ring(side,8,10),ring(add(mixV(side,front,.56f),vec(4*k,5,0)),8,9),ring(front,8,9)};
        for(int i=0;i<COUNT(jaw);i++)jaw[i].p=mandiblePoint(r,jaw[i].p);
        sweep(r,jaw,COUNT(jaw),vec(1,0,0),12,IVORY,FALSE);
        bulge(r,jaw[0].p,9,7,6,JOINT);
    }
}
// Show the same attachment lines used by the skin solver. A common
// commissure moves under the combined pull of all three corner muscles.
static void facialMuscles(Rig *r){
    const FacialFrame *face=r->face;
    studyHead(r);
    for(int j=0;j<2;j++){
        const FaceSide *s=face->side+j;
        float k=j?1.f:-1.f;
        Vec angle=mandiblePoint(r,s->angle);
        const CranialSide *b=face->bone.side+j;
        Vec cheek=add(mixV(b->arch,angle,.51f),vec(k*(6+b->bulge),4,0));
        belly(r,b->arch,cheek,angle,b->thickness+b->bulge,6,RED);
        for(int i=0;i<FACE_LINES;i++){
            const FaceLine *line=s->line+i;
            Vec origin=line->origin;
            Vec v=add(line->insertion,musclePull(s,line->insertion));
            v.y-=3;
            float stretch=1-line->travel/line->length;
            Vec middle=add(mixV(origin,v,.5f),vec(1.5f*k,3,0));
            belly(r,origin,middle,v,4.4f/root(stretch),2.1f,i%2?RED:LIGHT_RED);
        }
        float squeeze=r->expression.muscle[j].orbital;
        Ring band[29];
        for(int i=0;i<COUNT(band);i++){
            float a=2*PI*i/(COUNT(band)-1),x=cosine(a),z=sine(a);
            Vec rim=orbitalRim(b,x,z);
            Vec v=mixV(rim,s->orbit,.14f+.10f*squeeze);
            band[i]=ring(add(v,vec(0,4,0)),2,4.5f+.5f*squeeze);
        }
        sweep(r,band,COUNT(band),vec(0,1,0),8,RED,TRUE);
        Vec brow=add(b->roof,vec(0,4,3*r->expression.muscle[j].frontalis));
        belly(r,brow,add(brow,vec(-k*2,4,23)),add(brow,vec(-k*4,-9,51)),15,3,LIGHT_RED);
        Vec corner=s->line[SMILE_LINE].insertion;
        corner=add(corner,musclePull(s,corner));
        for(int lower=0;lower<=1;lower++){
            Vec p=add(face->lip,vec(0,-4,lower?-5.f:5.f));
            if(lower)p=mandiblePoint(r,p);
            Vec mid=add(mixV(p,corner,.5f),vec(0,1,lower?-3.f:3.f));
            belly(r,p,mid,corner,4.5f,3,DARK_RED);
        }
    }
}
static void digits(Rig *r,float s,BOOL foot){
    for(int j=0;j<5;j++){
        float k=j-2.f;
        Vec a=foot?vec(s*(111+9*k),54,38):vec(s*(292-5*k),-9*k,801);
        Vec b=foot?vec(s*(110+19*k),143-4*k*k,24):vec(s*(298-11*k),-17*k,716+4*k*k);
        if(!foot&&!j)b=vec(321*s,61,758);
        pin(r,a,b,foot?9.f:6.f,foot?7.f:5.f,IVORY);
        int n=j?3:2;
        for(int z=0;z<n;z++){
            Vec d=foot?vec(0,26.f-z*7,0):vec(-s*2,2,(-36.f+z*8)*(1-.07f*k*k));
            if(!foot&&!j)d=vec(-s*4,20,-23);
            Vec c=add(b,d);
            float size=foot&&!j?8.f:5.f;
            oval(r,metres(b),metres(vec(size,size,size)),JOINT,SOLID,7,4);
            pin(r,b,c,size*.89f,size*.73f,IVORY);
            b=c;
        }
    }
}
// Solid anatomy has no texture coordinates. Store the signed bone link
// on the first vertex so overlapping joint surfaces stay independent.
static void bindSegment(Mesh *mesh,int *start,float link){
    while(*start<mesh->count)mesh->faces[(*start)++].a.u=link;
}
// These points have already passed through the arm IK and the finger
// flexion or contact constraints. Never reapply the rigid palm transform.
void posedDigits(Rig *r,const ArmJoints *arm){
    for(int j=0;j<5;j++){
        const Vec *d=arm->finger[j];
        Vec base=mixV(arm->wrist,d[0],.14f);
        for(int k=0;k<4;k++){
            float radius=(j==4?.0059f:.0052f)-.00055f*k;
            Vec delta=sub(d[k],base);
            if(dot(delta,delta)>.000001f)rod(r,base,d[k],radius,radius*.86f,IVORY,SOLID,7);
            if(k<3)oval(r,d[k],vec(radius,radius,radius),JOINT,SOLID,7,4);
            base=d[k];
        }
    }
}
static void limbs(Rig *r,float s,BOOL legs,BOOL following){
    int start=r->mesh->count;
    if(legs){
        bulge(r,vec(82*s,0,916),24,25,25,IVORY);
        pin(r,vec(82*s,0,916),vec(s*122,0,883),16,20,IVORY);
        shaft(r,vec(125*s,-4,905),vec(91*s,6,512),23,14,32,12);
        for(int k=-1;k<=1;k+=2)bulge(r,vec(91*s+k*16,0,519),15,24,19,JOINT);
        bindSegment(r->mesh,&start,s);
        bulge(r,vec(95*s,37,534),18,11,23,JOINT);
        bindSegment(r->mesh,&start,4*s);
        shaft(r,vec(91*s,6,515),vec(107*s,0,65),32,13,21,10);
        for(int k=-1;k<=1;k+=2)bulge(r,vec(91*s+k*15,4,497),17,21,6,JOINT);
        bulge(r,vec(93*s,23,480),10,9,13,IVORY);
        shaft(r,vec(123*s,2,492),vec(138*s,-6,49),10,7,12,-4);
        bindSegment(r->mesh,&start,2*s);
        bulge(r,vec(s*110,-6,66),23,28,20,JOINT);
        bulge(r,vec(s*110,-21,38),29,40,25,IVORY);
        bulge(r,vec(s*110,20,47),34,48,25,IVORY);
        digits(r,s,TRUE);
    }else{
        bulge(r,vec(s*175,0,1390),25,24,24,IVORY);
        shaft(r,vec(s*175,0,1390),vec(s*238,0,1086),22,11,24,-5);
        bulge(r,vec(s*227,0,1086),12,17,13,JOINT);
        bulge(r,vec(s*250,3,1087),11,13,12,JOINT);
        bulge(r,vec(s*216,-1,1093),8,9,9,IVORY);
        bindSegment(r->mesh,&start,s);
        shaft(r,vec(s*231,-9,1098),vec(s*282,-14,812),16,7,10,-4);
        bulge(r,vec(s*230,-16,1094),11,10,15,IVORY);
        bulge(r,vec(s*248,7,1074),11,11,5,JOINT);
        shaft(r,vec(s*246,10,1085),vec(s*297,14,810),10,8,15,4);
        bindSegment(r->mesh,&start,2*s);
        bulge(r,vec(s*291,3,808),20,27,11,JOINT);
        if(!following&&!liftingHand(&r->load,(int)s))digits(r,s,FALSE);
    }
    bindSegment(r->mesh,&start,3*s);
}
// The three deltoid heads share the insertion on the humerus. The
// origins coincide with the distal clavicle, acromion and scapular spine
// used in girdle(). Pose the fibres once, in poseLimbs, after assembly.
static void deltoid(Rig *r,float s,const Anatomy *body){
    const Shoulder *q=body->shoulder+(s>0);
    Bundle f={body->follow,ARM_MUSCLE,s};
    Vec tendon=vec(210*s,0,1245);
    muscleBelly(r,vec(147*s,32,1415),vec(185*s,36,1361),
        add(tendon,vec(-3*s,6,5)),31,26,LIGHT_RED,q,1,&f);
    muscleBelly(r,vec(171*s,10,1411),vec(204*s,0,1360),
        tendon,32,35,RED,q,0,&f);
    muscleBelly(r,vec(144*s,-64,1386),vec(184*s,-37,1353),
        add(tendon,vec(-3*s,-6,6)),32,25,DARK_RED,q,-1,&f);
}
// Endpoints follow the same bony landmarks as the articulated layers.
static void muscles(Rig *r,float s,int group,const Anatomy *body){
    float b=body->breath;
    Bundle f={body->follow,group,s};
    const Shoulder *q=body->shoulder+(s>0);
    if(group==NECK_MUSCLE){
        contract(r,&f,vec(53*s,-8,1620),vec(34*s,31,1512),vec(12*s,81,1388),15,12,RED);
        contract(r,&f,vec(23*s,44,1576),vec(14*s,48+5*body->swallow,1499),vec(7*s,71,1396),10,8,LIGHT_RED);
        // Superior trapezius fans from the neck into the spine of
        // the scapula. Its medial attachments stay on the midline.
        Vec ridge=shoulderPoint(q,s,vec(144*s,-64,1386));
        Vec high=shoulderPoint(q,s,vec(157*s,-26,1401));
        Vec stretch=mul(neckStretch(q,s,.68f,1.474f),1000);
        f.midDelta=stretch;f.endDelta=sub(high,vec(157*s,-26,1401));
        float size=r->load.kind?0:q->activation;
        contract(r,&f,vec(22*s,-62,1613),add(vec(55*s,-64,1474),stretch),high,
            37+4*size,20+3*size,DARK_RED);
        Vec pull=sub(ridge,vec(144*s,-64,1386));
        f.midDelta=mul(pull,.56f);f.endDelta=pull;
        contract(r,&f,vec(7*s,-83,1441),add(vec(72*s,-84,1422),f.midDelta),ridge,24,14,RED);
        f.midDelta=mul(pull,.47f);
        contract(r,&f,vec(8*s,-92,1287),add(vec(60*s,-108,1364),f.midDelta),ridge,29,11,DARK_RED);
    }else if(group==CHEST_MUSCLE){
        // The sternal origin expands with breathing, while the lateral
        // insertion follows the crest just below the humeral head.
        Vec socket=shoulderPoint(q,s,vec(174*s,-2,1394));
        float a=1.45f*q->flexion,c=cosine(a),sn=sine(a);
        for(int j=0;j<4;j++){
            float h=1366.f-32*j;
            float arm=38.f+j*9;
            Vec end=add(socket,vec((4+.12f*arm)*s,18*c+arm*sn,18*sn-arm*c));
            Vec pull=sub(end,vec((178+.12f*arm)*s,16,1394-arm));
            Vec mid=add(vec(79*s,98+6*b-j*4,h+10*j),mul(pull,.37f));
            f.midDelta=mul(pull,.37f);f.endDelta=pull;
            contract(r,&f,vec(4*s,96+7*b,h),mid,end,25,r->load.kind?23:23+2*q->activation,j%2?RED:LIGHT_RED);
        }
        f.midDelta=f.endDelta=vec(0,0,0);
        contract(r,&f,vec(s*63,-87,1404),vec(s*91,-105,1274),vec(s*33,-82,1040),75,22,DARK_RED);
        contract(r,&f,vec(s*146,26,1234),vec(s*116,46,1126),vec(s*91,30,977),34,45,RED);
        for(int j=0;j<4;j++){
            float h=1217.f-67*j;
            contract(r,&f,vec(33*s,90,h+18),vec(33*s,94+4*b,h-18),vec(29*s,84,h-55),30,18,j%2?RED:LIGHT_RED);
        }
        for(int j=0;j<5;j++){
            float h=1331.f-j*29;
            contract(r,&f,vec(111*s,67,h),vec(139*s,37,h-24),vec(144*s,-15,h-61),14,15,LIGHT_RED);
        }
    }else if(group==ARM_MUSCLE){
        linkedBelly(r,f,LONG_BICEPS,vec(170*s,27,1371),vec(204*s,32,1214),vec(246*s,23,1045),37,28,LIGHT_RED);
        contract(r,&f,vec(155*s,28,1370),vec(190*s,40,1217),vec(246*s,23,1045),19,16,RED);
        linkedBelly(r,f,LONG_TRICEPS,vec(168*s,-31,1379),vec(206*s,-33,1220),vec(229*s,-24,1064),39,27,DARK_RED);
        contract(r,&f,vec(198*s,-16,1318),vec(231*s,-21,1208),vec(229*s,-24,1064),23,19,RED);
        linkedBelly(r,f,BRACHIALIS,vec(215*s,16,1208),vec(234*s,7,1134),vec(239*s,12,1070),29,21,RED);
        contract(r,&f,vec(245*s,-2,1146),vec(267*s,19,1022),vec(295*s,16,842),29,23,RED);
        contract(r,&f,vec(218*s,2,1096),vec(239*s,22,1002),vec(279*s,4,812),22,23,LIGHT_RED);
        contract(r,&f,vec(252*s,-9,1090),vec(261*s,-24,991),vec(293*s,-13,810),32,22,DARK_RED);
    }else{
        linkedBelly(r,f,GLUTEUS,vec(56*s,-68,1002),vec(82*s,-75,916),vec(130*s,-16,803),76,49,RED);
        // Gluteus medius and a deeper adductor beside the femoral head.
        contract(r,&f,vec(116*s,-29,1035),vec(143*s,-33,960),vec(129*s,-4,886),37,28,LIGHT_RED);
        contract(r,&f,vec(34*s,10,902),vec(60*s,1,787),vec(94*s,-8,635),28,20,DARK_RED);
        linkedBelly(r,f,RECTUS_FEMORIS,vec(113*s,25,980),vec(105*s,63,740),vec(96*s,34,531),43,33,LIGHT_RED);
        linkedBelly(r,f,VASTI,vec(138*s,3,916),vec(147*s,14,716),vec(104*s,34,511),39,55,RED);
        linkedBelly(r,f,VASTI,vec(68*s,9,880),vec(58*s,34,675),vec(82*s,33,505),36,41,RED);
        linkedBelly(r,f,HAMSTRINGS,vec(49*s,-21,868),vec(70*s,-49,719),vec(84*s,-14,497),47,38,DARK_RED);
        linkedBelly(r,f,HAMSTRINGS,vec(109*s,-25,900),vec(128*s,-46,720),vec(122*s,-15,504),34,37,RED);
        linkedBelly(r,f,HAMSTRINGS,vec(67*s,-37,884),vec(86*s,-62,717),vec(65*s,-27,486),20,17,RED);
        contract(r,&f,vec(124*s,34,964),vec(79*s,80,751),vec(66*s,14,498),14,11,0xba624b);
        linkedBelly(r,f,GASTROCNEMIUS,vec(72*s,-16,552),vec(88*s,-43,369),vec(108*s,-44,171),33,36,RED);
        linkedBelly(r,f,GASTROCNEMIUS,vec(120*s,-15,548),vec(127*s,-37,355),vec(112*s,-44,171),27,34,LIGHT_RED);
        linkedBelly(r,f,SOLEUS,vec(107*s,-24,470),vec(112*s,-47,299),vec(110*s,-45,164),37,20,DARK_RED);
        linkedBelly(r,f,TIBIALIS,vec(111*s,24,495),vec(115*s,32,340),vec(96*s,26,62),29,21,LIGHT_RED);
        contract(r,&f,vec(126*s,4,492),vec(141*s,-2,328),vec(136*s,-10,79),19,26,DARK_RED);
        Vec a=vec(s*110,-45,179),end=vec(s*110,-48,35);
        if(f.pose&&(r->load.kind||f.pose->motion.driven||f.pose->hasField)){
            a=bundlePoint(f.pose,5,s,TRUE,a,0);
            end=bundlePoint(f.pose,5,s,TRUE,end,1);
        }
        pin(r,a,end,11,9,FASCIA);
    }
}
void skeleton(Rig *rig,const Anatomy *body){
    Rig part;
    if(organRig(&part,rig,body,FACE_MUSCLE))facialMuscles(&part);
    for(int id=SKULL;id<=LEG_MUSCLE;id++){
        if(!organRig(&part,rig,body,id))continue;
        switch(id){
            case SKULL:skull(&part);break;
            case SPINE:column(&part);break;
            case RIBS:cage(&part,body);break;
            case PELVIS:basin(&part);break;
            case ARM_BONES:case LEG_BONES:
                limbs(&part,-1,id==LEG_BONES,body->follow!=NULL);
                limbs(&part,1,id==LEG_BONES,body->follow!=NULL);break;
            case ARM_MUSCLE:case LEG_MUSCLE:{
                int start=part.mesh->count;
                if(id==ARM_MUSCLE){
                    deltoid(&part,-1,body);bindSegment(part.mesh,&start,-6);
                    deltoid(&part,1,body);bindSegment(part.mesh,&start,6);
                }
                muscles(&part,-1,id,body);bindSegment(part.mesh,&start,-5);
                muscles(&part,1,id,body);bindSegment(part.mesh,&start,5);
                break;
            }
            default:
                muscles(&part,-1,id,body);muscles(&part,1,id,body);break;
        }
    }
}
