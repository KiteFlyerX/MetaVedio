#include "active.h"

static float magnitude(float v){return v<0?-v:v;}
static float bendAngle(float cosineValue){
    float c=clamp(magnitude(cosineValue),0,1);
    float a=root(1-c)*(1.570729f+c*(-.2121144f+c*(.074261f-.0187293f*c)));
    return cosineValue<0?PI-a:a;
}
static float sagittal(Vec segment){
    float c=-segment.z/root(clamp(segment.y*segment.y+segment.z*segment.z,.000001f,1));
    return (segment.y<0?-1.f:1.f)*bendAngle(c);
}
static void coordinates(float *q,const LegPose *l,ArmAngles arm,float lean){
    Vec a=unit(sub(l->knee,l->hip)),b=unit(sub(l->ankle,l->knee));
    q[ARM_RAISE]=arm.upper;
    q[ARM_BEND]=arm.fore-arm.upper;
    q[HIP_FLEX]=sagittal(a)+lean;
    q[KNEE_FLEX]=bendAngle(dot(a,b));
    q[ANKLE_FLEX]=l->pitch-sagittal(b);
}
static void excitation(float *drive,const MusclePair *tone,const LegPose *leg){
    float ext=tone[SOFT_THIGH].front,flex=tone[SOFT_THIGH].back,push=tone[SOFT_CALF].back;
    float effort[PATH_COUNT]={
        tone[SOFT_UPPER].front,tone[SOFT_UPPER].back,.64f*tone[SOFT_UPPER].front+.36f*tone[SOFT_FOREARM].front,
        .75f*ext+.22f*leg->flight,ext,flex,.68f*push+.32f*flex,push,tone[SOFT_CALF].front,
        .56f*ext+.29f*flex+.19f*leg->reaction
    };
    memcpy(drive,effort,sizeof effort);
}

// Integrate displacement relative to the authored guide. Antagonists
// stiffen the joint. Relative muscle/fascia motion contributes damping.
static float resistance(MusclePair tone,const FibreBand *b){
    Vec shear=sub(b->muscle.pull,b->fascia.pull);
    float antagonist=tone.front<tone.back?tone.front:tone.back;
    return 1+.82f*antagonist+clamp(44*root(dot(shear,shear)),0,.35f);
}
static void integrate(Response *r,float acceleration,float dt,float limit){
    r->speed+=dt*acceleration;
    float q=r->position+dt*r->speed;
    r->position=clamp(q,-limit,limit);
    if(q!=r->position)r->speed=0;
}
// Two-link inertia in relative coordinates. Knee flexion rotates the
// shin opposite to hip flexion, elbow flexion adds to shoulder flexion.
static void swingPair(Response *r,const float *moment,float angle,float inertia,float dt,
        float proximal,float distal,BOOL leg){
    float a=leg?.455f:.316f,b=leg?.455f:.271f;
    float m=(leg?7.1f:1.95f)*inertia,n=(leg?4.3f:1.48f)*inertia;
    float coupling=.5f*n*a*b*cosine(angle);
    float cc=n*b*b/3;
    float aa=m*a*a/3+n*a*a+cc+2*coupling;
    float ac=(leg?-1.f:1.f)*(cc+coupling);
    float omega=leg?19.f:22.f;
    // Progressive restoring stiffness keeps a sustained biceps pull
    // away from the hard excursion stop.
    if(!leg)distal*=1+64*r[1].position*r[1].position;
    float gain=omega*omega;
    float damping=1.64f*omega+dt*gain;
    float ta=moment[0]-aa*proximal*(gain*r[0].position+damping*r[0].speed);
    float tc=moment[1]-cc*distal*(gain*r[1].position+damping*r[1].speed);
    // Implicit spring and damping terms keep the solve stable when
    // the two links align and the off-diagonal inertia is large.
    aa*=1+proximal*dt*damping;
    cc*=1+distal*dt*damping;
    float inverse=1/(aa*cc-ac*ac);
    integrate(r,(cc*ta-ac*tc)*inverse,dt,.105f);
    integrate(r+1,(aa*tc-ac*ta)*inverse,dt,leg?.19f:.24f);
}
// Virtual work at a fixed ankle. In absolute thigh/shin coordinates
// knee flexion is h-s, dorsiflexion is pitch-s. Solve the damped
// transpose Jacobian for force on the pelvis, even at near extension.
static Vec supportForce(const LegPose *leg,const float *moment,float height){
    Vec a=sub(leg->knee,leg->hip),b=sub(leg->ankle,leg->knee);
    float ht=moment[HIP_FLEX]+moment[KNEE_FLEX];
    float st=-moment[KNEE_FLEX]-moment[ANKLE_FLEX];
    float yy=a.z*a.z+b.z*b.z+.009f,zz=a.y*a.y+b.y*b.y+.009f;
    float yz=-a.z*a.y-b.z*b.y;
    float y=a.z*ht+b.z*st,z=-a.y*ht-b.y*st;
    float scale=1/(height*(yy*zz-yz*yz));
    return vec(0,clamp((zz*y-yz*z)*scale,-160,160),clamp((yy*z-yz*y)*scale,-320,320));
}
static Vec flex(Vec v,float angle){
    float c=cosine(angle),s=sine(angle);
    return vec(v.x,c*v.y-s*v.z,s*v.y+c*v.z);
}
// Preserve both bone lengths, including the lateral component. When
// clearance runs out, reduce joint excursion instead of translating
// the planted shoe or flattening the lower leg.
static void swingFoot(LegPose *l,const Response *r,float weight,float width){
    Vec a=sub(l->knee,l->hip),b=sub(l->ankle,l->knee);
    float bend=bendAngle(dot(unit(a),unit(b)));
    float h=r[HIP_FLEX].position;
    float k=clamp(r[KNEE_FLEX].position,.045f-bend,2.75f-bend);
    float pitch=h-k+r[ANKLE_FLEX].position;
    float low=0,high=weight;
    for(int i=0;i<10;i++){
        float w=i?.5f*(low+high):high;
        Vec knee=add(l->hip,flex(a,w*h));
        Vec ankle=add(knee,flex(b,w*(h-k)));
        float angle=l->pitch+w*pitch;
        Vec sole=sub(ankle,turn(vec(0,-.092f*sine(angle),.092f*cosine(angle)),l->yaw));
        float clearance=sole.z+(angle>0?-.069f:.201f)*width*sine(angle);
        if(clearance<0){high=w;continue;}
        low=w;
        l->knee=knee;l->ankle=ankle;l->sole=sole;
        if(!i)break;
    }
    l->pitch+=low*pitch;
}
static Vec reachable(const BodyMotion *base,Vec shift,Vec *release){
    // Only a loaded leg can stop the pelvis rising. A foot in flight
    // follows the excess translation with a smooth release at toe-off.
    release[0]=release[1]=vec(0,0,0);
    float a=dot(shift,shift);
    if(a<1.e-16f)return vec(0,0,0);
    float t=1,bound[2]={1,1};
    for(int k=0;k<2;k++){
        Vec d=sub(base->leg[k].hip,base->leg[k].ankle);
        // Near extension the inverse knee angle has a very large slope.
        // Limit the change in knee height above the hip-ankle chord
        // before projecting, to avoid a sudden snap on weight transfer.
        float span=dot(d,d),b=dot(d,shift);
        float depth=root(clamp(.455f*.455f-.25f*span,0,1));
        float low=clamp(depth-.036f,.02133f,.455f),high=depth+.036f;
        float longer=clamp(.91f*.91f-4*low*low-span,0,1);
        float shorter=4*high*high+span-.91f*.91f;
        if(a+2*b>longer)bound[k]=clamp((root(b*b+a*longer)-b)/a,0,1);
        if(b<0&&b*b>a*shorter)bound[k]=clamp(shorter/(-b+root(b*b-a*shorter)),0,bound[k]);
        float u=shift.z>0?clamp(6*base->leg[k].flight,0,1):0;
        t=clamp(bound[k]+(1-bound[k])*u*u*(3-2*u),0,t);
    }
    for(int k=0;k<2;k++)if(t>bound[k])release[k]=mul(shift,t-bound[k]);
    return mul(shift,t);
}
void drivePose(ActiveState *state,BodyMotion *motion,FibreField *field,
        const MusclePair tone[2][4],const ArmAngles arm[2],float wave,float seat,
        float height,float width,Physique traits,float dt){
    BodyMotion base=*motion;
    float ref[2][FLEX_AXES],input[2][PATH_COUNT],stiff[2][4];
    for(int k=0;k<2;k++){
        coordinates(ref[k],base.leg+k,arm[k],base.lean);
        excitation(input[k],tone[k],base.leg+k);
        for(int j=0;j<4;j++)stiff[k][j]=resistance(tone[k][j],&field->side[k][j]);
    }
    if(!state->ready)memcpy(state->guide,ref,sizeof ref);
    float mass=traits.kg?traits.kg/72.f:width*width*height,inertia=mass*height*height;
    float transfer=4*seat*(1-seat);
    float stride=base.walking?base.effort:0;
    float legGain=clamp(stride+transfer,0,1);
    int ticks=maxI(1,(int)(240*dt+.9999f));
    float h=dt/ticks;
    for(int tick=1;tick<=ticks;tick++){
        Vec force={0};
        for(int k=0;k<2;k++){
            float q[FLEX_AXES];
            for(int j=0;j<FLEX_AXES;j++){
                float start=state->guide[k][j];
                q[j]=start+(ref[k][j]-start)*tick/ticks+state->offset[k][j];
            }
            MuscleBank *bank=field->bank+k;
            pullTendons(bank,q,input[k],height,width,relativeLevel(traits.strength),h);
            Response *r=state->joint[k];
            const float *m=bank->moment;
            swingPair(r,m,q[ARM_BEND],inertia,h,stiff[k][0],stiff[k][1],FALSE);
            swingPair(r+HIP_FLEX,m+HIP_FLEX,q[KNEE_FLEX],inertia,h,stiff[k][2],stiff[k][3],TRUE);
            Response *ankle=r+ANKLE_FLEX;
            float torque=m[ANKLE_FLEX]/(.042f*inertia);
            integrate(ankle,torque-stiff[k][3]*(4400*ankle->position+104*ankle->speed),h,.23f);
            float weight=base.walking?clamp(base.leg[k].reaction,0,1):.5f;
            Vec support=mul(supportForce(base.leg+k,m,height),weight);
            support.x=(k?1.f:-1.f)*.21f*support.z;
            force=add(force,support);
        }
        Response *rootState=state->root;
        float f[3]={force.x,force.y,force.z};
        for(int j=0;j<3;j++){
            Response *r=rootState+j;
            float omega=j==2?17.f:19.f;
            integrate(r,f[j]/(38.f*mass)-omega*(omega*r->position+1.72f*r->speed),h,j==2?.026f:.015f);
        }
        Vec delta=vec(rootState[0].position,rootState[1].position,rootState[2].position);
        Vec release[2];
        delta=reachable(&base,mul(delta,legGain),release);
        motion->center=add(base.center,delta);
        for(int k=0;k<2;k++){
            Response *r=state->joint[k];
            float armGain=clamp(stride+(k?wave:0),0,1)*(1-seat);
            motion->shoulderLift[k]=armGain*r[ARM_RAISE].position;
            motion->elbowFlex[k]=armGain*r[ARM_BEND].position;
            LegPose *leg=motion->leg+k;
            *leg=base.leg[k];
            if(legGain>0){
                leg->hip=add(leg->hip,delta);
                leg->ankle=add(leg->ankle,release[k]);
                leg->sole=add(leg->sole,release[k]);
                solveKnee(leg,base.kneeTurn[k]);
                if(leg->flight>0)swingFoot(leg,r,leg->flight*legGain,width);
            }
            // Feed the constrained pose, not the unconstrained motor
            // angle, back to the next tendon excursion evaluation.
            ArmAngles moved=arm[k];
            moved.upper+=motion->shoulderLift[k];
            moved.fore+=motion->shoulderLift[k]+motion->elbowFlex[k];
            float *offset=state->offset[k];
            coordinates(offset,leg,moved,base.lean);
            for(int j=0;j<FLEX_AXES;j++)offset[j]-=ref[k][j];
        }
    }
    memcpy(state->guide,ref,sizeof ref);
    state->ready=TRUE;
}

static float separation(Vec a,Vec b){
    Vec d=sub(a,b);
    return root(dot(d,d));
}
static BOOL isolateActuators(const BodyMotion *base){
    // The guide and load stay identical. Only flexor vs extensor
    // recruitment changes. The other arm must give an identical result.
    float bend[2],other[2];
    for(int trial=0;trial<2;trial++){
        ActiveState state={0};
        FibreField field={0};
        MusclePair tone[2][4]={0};
        ArmAngles guide[2]={{0,.54f},{0,.54f}};
        tone[0][0]=trial?(MusclePair){0,.92f}:(MusclePair){.92f,0};
        for(int j=0;j<9;j++){
            BodyMotion m=*base;
            drivePose(&state,&m,&field,tone,guide,0,0,1,1,(Physique){0},1.f/30);
            other[trial]=m.elbowFlex[1];
            bend[trial]=m.elbowFlex[0];
        }
    }
    return bend[0]>.01f&&bend[1]<-.01f&&other[0]==other[1];
}
BOOL activeTests(void){
    static Object walker;
    static Rig rig;
    static FibreField field;
    walker=(Object){.id=1,.size={1,1,1},.walk=1,.count=4};
    float rootPeak=0,kneePeak=0,swingPeak=0,error=0;
    int support=0;
    for(int pass=0;pass<3;pass++){
        int fps=pass==0?24:pass==1?30:60;
        static const float y[]={0,1.2f,4.2f,5.4f};
        for(int j=0;j<4;j++)walker.keys[j]=(Key){fps*j,0,{{0,y[j],0},0,0}};
        for(int j=0;j<=3*fps;j++){
            Pose p=atFrame(&walker,j);
            BodyMotion base=bodyMotion(&walker,p,NULL,NULL,j,fps,1,1,0,0),m=base;
            if(j==fps&&!isolateActuators(&base))return FALSE;
            poseFibres(&field,NULL,&rig,&walker,p,&m,j,fps,1,1);
            float rise=separation(base.center,m.center);
            if(rise>rootPeak)rootPeak=rise;
            for(int k=0;k<2;k++){
                const LegPose *a=base.leg+k,*b=m.leg+k;
                float thigh=separation(b->knee,b->hip),shin=separation(b->ankle,b->knee);
                if(!(magnitude(thigh-.455f)<.00004f&&magnitude(shin-.455f)<.00004f))return FALSE;
                float edge=b->pitch>0?-.069f:.201f;
                if(!(b->sole.z+edge*sine(b->pitch)>-.00001f))return FALSE;
                float delta=separation(a->knee,b->knee);
                if(delta>kneePeak)kneePeak=delta;
                if(a->flight){
                    float moved=separation(a->sole,b->sole);
                    if(moved>swingPeak)swingPeak=moved;
                }else{
                    float moved=separation(a->sole,b->sole)+separation(a->ankle,b->ankle);
                    if(moved>error)error=moved;
                    if(b->pitch!=a->pitch||b->yaw!=a->yaw)return FALSE;
                    support++;
                }
            }
        }
    }
    WCHAR msg[164];
    wsprintfW(msg,L"Active 24/30/60: pelvis %d, knee %d, swing %d um, %d fixed shoes, drift %d um\r\n",
        (int)(rootPeak*1.e6f),(int)(kneePeak*1.e6f),(int)(swingPeak*1.e6f),support,(int)(error*1.e6f));
    logLine(msg);
    return rootPeak>.001f&&rootPeak<.04f&&kneePeak>.002f&&kneePeak<.07f&&
        swingPeak>.003f&&swingPeak<.18f&&support>200&&error==0;
}
