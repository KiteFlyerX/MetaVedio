#include "skid.h"
#include "anatomy.h"
#include "motion.h"
#include "bodyfit.h"
#include "grip.h"
#include "walk.h"
#include "team.h"
#include "cloth.h"

// Each section is an elliptical cross-section of a continuous swept mesh.
// t is the distance along its axis; front is a shift in the sagittal plane.
typedef CoatCut Section;
static float sq(float x){return x*x;}
static void surface(Rig *r,Vec from,Vec to,const Section *sections,int count,
                  float width,U32 color,int material,int sides,const float *pad){
    Vec axis=sub(to,from);
    Vec dir=unit(axis);
    // Project the lateral axis onto the joint plane. A seated thigh can be
    // parallel to +Y, so using +Y as the reference would collapse the ring.
    Vec across=unit(sub(vec(1,0,0),mul(dir,dir.x)));
    Vec front=cross(dir,across);
    if(dir.z<0)front=mul(front,-1);
    Vertex ring[33];
    float length=root(dot(axis,axis));
    for(int k=0;k<count;k++){
        Section s=sections[k],a=sections[maxI(k-1,0)],b=sections[minI(k+1,count-1)];
        float inv=width/((b.t-a.t)*length);
        Vec origin=add(mixV(from,to,s.t),mul(front,s.front*width));
        Vertex last={0},prev={0};
        for(int j=0;j<=sides;j++){
            float u=(float)j/(float)sides;
            float cs=cosine(2*PI*u),sn=sine(2*PI*u);
            float crease=material==CLOTH?.008f*sine(12*PI*u+7*s.t):material==RIB?.022f*sine(10*PI*u+40*s.t):0;
            // Give the low hem ease over both hips, fading out by the waist.
            float ease=material==CLOTH&&s.width>.14f?clamp((1.03f-s.t)*4,0,.38f):0;
            Vec offset=add(mul(across,cs*s.width),mul(front,sn*s.depth*(1+ease*cs*cs)));
            Vec radial=add(mul(across,cs/s.width),mul(front,sn/s.depth));
            float slope=(cs*cs*(b.width-a.width)/s.width+sn*(sn*(b.depth-a.depth)+b.front-a.front)/s.depth)*inv;
            if(material==CLOTH&&s.width<.082f&&s.t>.65f&&s.t<1){
                float fold=cosine(37*s.t+4*cs+1.7f*sn);
                crease+=.037f*fold;
                slope+=.2f*fold/s.width;
            }
            Vec normal=sub(radial,mul(dir,slope));
            Vec point=add(origin,mul(offset,width*(1+crease)));
            if(pad){
                float y=point.y/width;
                float mid=pad[1]*(.5f+.5f*cs)+pad[2]*(.5f-.5f*cs);
                float local=mid+(pad[0]-mid)*clamp((.085f-y)/.13f,0,1)+
                    (pad[3]-mid)*clamp((y-.089f)/.087f,0,1);
                // Keep the outsole flat. The compressed welt spreads
                // laterally and the leather follows the displaced ankle.
                point.z-=local*clamp(s.t/.023f,0,1);
                point.x+=.31f*local*cs*clamp(1-s.t/.060f,0,1);
            }
            Vertex p=sample(r,point,normal,u,material==RIB?s.t*.8f:s.t*length*2);
            if(material==NECK_MAP){p.u=cs;p.v=sn;p.bounce=s.t*1000;}
            if(k&&j){
                emit(r,last,ring[j],p,color,material);
                emit(r,last,p,prev,color,material);
            }
            if(k)last=ring[j];
            ring[j]=p;prev=p;
        }
    }
}
static void sweep(Rig *r,Vec from,Vec to,const Section *sections,int count,
                  float width,U32 color,int material,int sides){
    surface(r,from,to,sections,count,width,color,material,sides,NULL);
}
static void line(Rig *r,Vec a,Vec b,float radius,U32 color){
    rod(r,a,b,radius,radius*.83f,color,SOLID,5);
}
// Compact-support falloff for sculpting the shared skin topology in metres.
static float mound(float x,float z,float width,float height){
    float t=clamp(1-sq(x/width)-sq(z/height),0,1);
    return t*t*(3-2*t);
}
static float ratio(int value){return value?value*.01f:1;}
// A single local frame carries the palm, thumb and curled fingers through
// resting, walking, bracing on the lap and waving. No topology switch at
// the first frame of a gesture.
static void hand(Rig *r,Vec wrist,Vec swing,Vec forearm,float k,float pendulum,float effort,U32 skin,ArmJoints *arm,
                 const ContactPatch *patch,ContactPatch *probe){
    float wave=k>0?r->greeting:0,lap=r->seated*(1-wave);
    float tilt=(.13f+.37f*pendulum)*(1-lap-wave)+1.32f*lap+2.94f*wave;
    Vec down=unit(vec(-.17f*k*lap,sine(tilt),-cosine(tilt)));
    // A protective reach straightens the relaxed wrist. Preserve the
    // palm orientation imposed by load handles and planted contacts.
    float guardHand=0;
    BOOL freeHand=!patch&&!r->drop&&!r->load.kind&&(r->timeline||(r->action&&r->action->action==WALK_TO))&&
        (!r->action||r->action->action==WALK_TO||r->action->action==STAY||r->action->action==GREET);
    if(freeHand){
        guardHand=r->expression.startle;
        float align=(.53f+.36f*guardHand)*(1-lap)*(1-.64f*wave);
        down=unit(mixV(down,unit(forearm),align));
    }
    float roll=1.38f*lap+1.15f*wave;
    if(freeHand)roll+=(.11f+.17f*guardHand+.09f*r->expression.finger[k>0])*(1-lap-wave);
    Vec side=vec(k*sine(roll),cosine(tilt)*cosine(roll),sine(tilt)*cosine(roll));
    float running=patch||r->drop?0:clamp(root(dot(swing,swing)),0,1);
    if(running>0){
        down=unit(mixV(down,unit(swing),.94f*running));
        side=unit(cross(down,vec(-1,0,0)));
    }
    const Protection *guard=&r->load.protect;
    float open=patch?r->brace.reach:0;
    if(guard->side&&patch)open=k==guard->side?guard->plant:guard->join;
    if(r->drop){
        const DropSample *f=r->drop->sample;
        Vec axis=sub(f->pos[D_HAND+(k>0)],f->pos[D_WRIST+(k>0)]);
        down=unit(projectAxes(&f->torso,axis));down.z/=r->scale.z;down=unit(down);
        int palm=k>0;
        open=f->guard+f->reach[palm]*(1-f->guard);
        side=unit(cross(down,vec(-1,0,0)));
        if(side.z*side.z>.999f)side=unit(cross(down,vec(0,0,1)));
        Vec toward=projectAxes(&f->torso,vec(0,0,-1));
        Vec flat=mul(cross(down,toward),k);
        float align=clamp((.26f-f->pos[D_HAND+(k>0)].z)*5,0,1);
        if(dot(flat,flat)>.01f){
            flat=unit(flat);
            side=unit(mixV(side,flat,align));
        }
        if(f->phase>=RISE_EXTEND&&r->drop->scene.entry.mass){
            float release=clamp((f->pos[D_HAND+palm].z-.38f)*3,0,1)*(1-open);
            float rollBack=release*(.16f+.26f*r->expression.finger[palm]);
            side=unit(add(side,vec(k*rollBack,0,0)));
        }
        if(f->reach[palm]>0){
            // Rotate the palm onto the surface before loading it. The
            // wrist stays with the forearm as the fingertips slide.
            Vec outward=f->palmWall[palm]>0?f->pad[D_HAND+palm].normal:mul(r->drop->scene.entry.aim,-1);
            Vec wall=projectAxes(&f->torso,outward);
            Vec tangent=sub(down,mul(wall,dot(wall,down)));
            if(dot(tangent,tangent)>.01f){
                float amount=f->reach[palm];
                down=unit(mixV(down,unit(tangent),amount));
                side=unit(mixV(side,mul(unit(cross(wall,down)),k),amount));
            }
        }
    }else if(open&&guard->side){
        // Start palm down, matching the released crate grip. Rotate the
        // receiving hand about the forearm without flipping the fingers.
        float u=clamp(1.42f*open,0,1);
        u=u*u*(3-2*u);
        down=unit(mixV(vec(0,1,0),patch->up,u));
        float angle=patch->out.z<0?PI*u:0;
        side=add(mul(cross(down,vec(0,0,1)),-k*cosine(angle)),vec(0,0,sine(angle)));
    }else if(open&&patch->out.z==1&&!r->helping&&r->action&&r->action->action==STUMBLE){
        // Spread the fingers before touchdown, parallel to the floor.
        float u=clamp(1.42f*open,0,1);
        down=unit(mixV(vec(0,0,-1),patch->up,u));
        side=mul(cross(patch->up,patch->out),-k);
    }else if(open){
        float u=clamp(1.52f*open,0,1);
        float turn=tilt+(PI-tilt)*u;
        down=unit(mixV(vec(0,sine(turn),-cosine(turn)),patch->up,u*u));
        side=unit(mixV(side,mul(cross(down,patch->out),-k),u));
    }
    side=unit(sub(side,mul(down,dot(side,down))));
    Vec inward=mul(cross(side,down),k);
    const Exchange *x=patch&&r->helping&&r->action->action==STUMBLE?
        exchangeAt(&r->route->brace,r->brace.time):NULL;
    const HandLoad *h=x?x->hand+(k<0):NULL;
    float pad=x?x->sleeve[k<0].palm*open:patch&&r->helping?r->brace.pad.palm*open:0;
    if(r->drop){
        const DropSample *f=r->drop->sample;
        float force=f->pad[D_HAND+(k>0)].force;
        pad=.0028f*force/(force+94.f);
    }
    Vec grip=add(wrist,mul(down,.066f));
    if(arm){
        arm->palm=world(r,grip);
        if(patch)*probe=(ContactPatch){world(r,add(wrist,add(mul(down,.049f),mul(inward,.017f-pad)))),inward,down};
    }
    // Four short rings give the palm different thickness and breadth.
    static const float stations[]={0,.020f,.049f,.066f,.076f};
    static const float widths[]={.024f,.033f,.039f,.036f,.026f};
    static const float depths[]={.020f,.020f,.017f,.014f,.006f};
    int slices=r->detail>=2?20:open?12:10;
    Vertex ring[21];
    for(int i=0;!arm&&i<COUNT(stations);i++){
        Vec centre=add(wrist,mul(down,stations[i]));
        Vertex prev={0},corner={0};
        for(int j=0;j<=slices;j++){
            float angle=2*PI*j/slices;
            float u=cosine(angle),v=sine(angle);
            float depth=depths[i];
            if(guard->side&&v>0)depth-=clamp(depth-.017f,0,.004f)*open;
            float load=mound(0,stations[i]-.049f,1,.041f)*pad;
            if(v>0)depth-=load*v*v;
            Vec point=add(centre,add(mul(side,u*(widths[i]+.42f*load)),mul(inward,v*depth)));
            Vec normal=add(mul(side,u/widths[i]),mul(inward,v/depths[i]));
            if(i==4)normal=add(normal,mul(down,94));
            // Four extensor ridges spread out from the same wrist.
            // Keep the contact plane of the palm and distal pads fixed.
            float spread=.41f+.59f*clamp(stations[i]/.066f,0,1);
            float ridge=0;
            for(int digit=0;digit<4;digit++)
                ridge+=mound(u*widths[i]-(.027f-.018f*digit)*spread,stations[i]-.045f,.006f,.04f);
            point=sub(point,mul(inward,clamp(-v,0,1)*ridge*(.0009f+.0012f*open)));
            Vertex next=sample(r,point,normal,(float)j/slices*.46f,stations[i]*2);
            if(i&&j){
                U32 tone=mixColor(skin,0x923f32,(int)(13+19*ridge+8*open))|SKIN;
                emit(r,corner,ring[j],next,tone,PORE);
                emit(r,corner,next,prev,tone,PORE);
            }
            if(i)corner=ring[j];
            ring[j]=prev=next;
        }
    }
    Vec base=add(wrist,add(mul(down,.021f),mul(side,.020f)));
    Vec joint=add(base,add(mul(down,.027f),mul(side,.022f+.010f*wave+.009f*open)));
    Vec thumb=add(joint,add(mul(down,.026f),mul(inward,.017f*(1-wave)+.006f*open)));
    if(guard->side)thumb=sub(thumb,mul(inward,.019f*open));
    Vec proximal=mixV(base,joint,.74f),thumbJoint=mixV(joint,thumb,.42f);
    BOOL wall=patch&&r->action&&r->action->action==STUMBLE&&!r->helping;
    if(h||wall){
        float follow=clamp((open-.80f)*5,0,1);
        Vec offset=sub(add(wrist,add(mul(down,.049f),mul(inward,.017f-pad))),patch->point);
        proximal=mixV(proximal,add(patch->pads[4][0],offset),follow);
        thumbJoint=mixV(thumbJoint,add(patch->pads[4][1],offset),follow);
        thumb=mixV(thumb,add(patch->pads[4][2],offset),follow);
        if(arm){
            probe->pads[4][0]=world(r,proximal);
            probe->pads[4][1]=world(r,thumbJoint);
            probe->pads[4][2]=world(r,thumb);
        }
    }
    if(arm){
        Vec *digit=arm->finger[4];
        digit[0]=world(r,base);
        digit[1]=world(r,patch?proximal:joint);
        digit[2]=world(r,thumbJoint);
        digit[3]=world(r,thumb);
    }
    if(!arm&&patch)
        braceDigit(r,0,down,side,inward,base,proximal,thumbJoint,thumb,skin,h?.5f*h->pad[0].compression:0);
    else if(!arm&&r->detail){
        // The tapered last ring lies at 1.34 of the terminal segment.
        // Keep the visible tip on the same point as the grasp solver.
        braceDigit(r,0,down,side,inward,base,proximal,thumbJoint,
            mixV(thumbJoint,thumb,1/1.34f),skin,pad);
    }else if(!arm){line(r,base,joint,.013f,skin);line(r,joint,thumb,.010f,skin);}
    static const float length[]={.071f,.078f,.073f,.061f};
    for(int i=0;i<4;i++){
        float gap=.027f-.018f*i;
        Vec p=add(grip,mul(side,gap));
        float curl=(.24f+.062f*i+.14f*effort)*(1-.84f*wave)*(1-.58f*lap);
        if(!patch&&!r->load.kind&&(!r->drop||r->drop->sample->phase==RISE_BALANCE))
            curl+=r->expression.finger[k>0]*(.58f+.14f*i)*(1-wave)*(1-running);
        curl+=running*(.96f+.085f*i);
        float spread=gap*(.18f+.62f*wave);
        curl*=1-.84f*guardHand;
        spread+=.71f*gap*guardHand;
        if(r->action&&r->action->action==STEADY_SELF){
            curl*=1-.77f*effort;
            spread+=gap*.54f*effort;
        }
        curl+=open*(.105f+.15f*r->brace.indent/.011f-curl);
        spread+=gap*.23f*open;
        Vec proximalAxis=add(mul(down,cosine(.47f*running)),mul(inward,sine(.47f*running)));
        Vec q=add(p,add(mul(proximalAxis,.54f*length[i]),mul(side,spread*.54f)));
        Vec distal=add(mul(down,cosine(curl)),mul(inward,sine(curl)));
        Vec last=add(q,add(mul(distal,.26f*length[i]),mul(side,spread*.26f)));
        float terminal=curl+.43f*running;
        Vec end=add(mul(down,cosine(terminal)),mul(inward,sine(terminal)));
        Vec tip=add(last,add(mul(end,.20f*length[i]),mul(side,spread*.20f)));
        if(patch){
            float follow=clamp((open-.80f)*5,0,1);
            Vec offset=sub(add(wrist,add(mul(down,.049f),mul(inward,.017f-pad))),patch->point);
            p=mixV(p,add(patch->pads[i][0],offset),follow);
            q=mixV(q,add(patch->pads[i][1],offset),follow);
            tip=mixV(tip,add(patch->pads[i][2],offset),follow);
            last=mixV(q,tip,.26f/.46f);
        }
        if(arm){
            Vec *digit=arm->finger[i];
            digit[0]=world(r,p);digit[1]=world(r,q);digit[2]=world(r,last);digit[3]=world(r,tip);
            if(patch){
                probe->pads[i][0]=digit[0];probe->pads[i][1]=digit[1];probe->pads[i][2]=digit[3];
            }
        }else if(patch){
            Vec rootJoint=add(wrist,add(mul(down,.051f),mul(side,.82f*gap)));
            braceDigit(r,i+1,down,side,inward,rootJoint,p,q,tip,skin,h?.5f*h->pad[i+1].compression:pad);
        }else if(r->detail){
            Vec rootJoint=sub(p,mul(down,.009f));
            braceDigit(r,i+1,down,side,inward,rootJoint,q,last,mixV(last,tip,1/1.34f),skin,pad);
        }else{
            line(r,p,q,.0089f,skin);line(r,q,last,.0076f,skin);line(r,last,tip,.0071f,skin);
        }
    }
}
static float bellFold(float delta,float width);
Vec trouserVertex(const Rig *r,const Fabric *panel,const FibreBand *band,const LegPose *leg,
        const TrouserRing *ring,int lower,float t,float c,float s,float width){
    Vec x=ring->x,y=ring->y,axis=ring->axis,centre=ring->centre;
    float w=ring->w,d=ring->d;
    Swatch h=clothAt(panel,c,s,.5f*(lower+t));
    float fold=bellFold(lower+t-1,.34f)*(.5f-.5f*s)*panel->squat;
    float ease=.005f*fold*sine(39*(t+lower)+3*c+56*h.carry);
    ease+=.0016f*bellFold(lower+t-1.89f,.16f)*cosine(37*t+4*c+1.7f*s);
    float bulge=h.skin+clamp(h.gap+ease,.0012f,.016f)-.006f;
    Vec offset=add(mul(x,c*(w+bulge)-s*h.skew),mul(y,s*(d+bulge)+c*h.skew));
    Vec point=add(centre,add(mul(offset,width),mul(axis,h.slide+h.carry)));
    if(band){
        Vec drift=fibreOffset(&band->skin,t,c,s,.5f*(w+d)*width);
        point=add(point,add(mul(x,drift.x),add(mul(y,drift.y),mul(axis,drift.z))));
    }
    if(leg->kneeLoad&&point.z<.065f){
        float flat=clamp(1-point.z/.065f,0,1)*leg->kneeLoad/(leg->kneeLoad+240);
        point=add(point,mul(x,.003f*c*flat));
        point.z=clamp(point.z+.002f*flat,0,.065f);
    }
    const Protection *guard=&r->load.protect;
    if(guard->kneel&&guard->side*leg->knee.x>0){
        float press=guard->kneeForce/360;
        float weight=bellFold(lower+t-1,.28f);
        point.x+=weight*c*.005f*press;
        point.z+=weight*.0028f*press*sine(65*(lower+t)+3*c);
        if(point.z<0)point.z=0;
    }
    return point;
}
// Follow the same rest profile as the trousers at rest. Recompute both
// tangents on the displaced fabric so travelling creases catch the light.
static void trouser(Rig *r,const Fabric *panel,Vec a,Vec b,const Section *path,
        int count,int lower,float width,U32 trousers,int sides,const FibreBand *band,const LegPose *leg){
    Vec axis=unit(sub(b,a));
    Vec x=unit(sub(vec(1,0,0),mul(axis,axis.x))),y=cross(x,axis);
    Vec ring[3][20];
    Vertex previous[21];
    float v[3];
    int n=0;
    for(int k=0;k<count;k++){
        Section start=path[k],end=path[minI(k+1,count-1)];
        int steps=r->detail?1+(int)((end.t-start.t)*(r->detail==2?24:12)):1;
        for(int j=0;j<steps;j++){
            float f=(float)j/steps,t=start.t+f*(end.t-start.t);
            float drive=lower?leg->calfDrive:leg->thighDrive;
            float factor=1+.052f*drive*mound(0,t-.36f,1,.37f);
            float w=start.width+f*(end.width-start.width),d=start.depth+f*(end.depth-start.depth);
            w/=factor;d*=factor;
            Vec centre=add(mixV(a,b,t),mul(y,width*(start.front+f*(end.front-start.front))));
            v[n%3]=lower+t;
            TrouserRing cut={centre,x,y,axis,w,d};
            for(int i=0;i<sides;i++){
                float angle=2*PI*i/sides,c=cosine(angle),s=sine(angle);
                ring[n%3][i]=trouserVertex(r,panel,band,leg,&cut,lower,t,c,s,width);
            }
            for(int p=n-1;p<=n-1+(k==count-1);p++){
                if(p<0)continue;
                Vec *lo=ring[maxI(0,p-1)%3],*mid=ring[p%3],*hi=ring[minI(n,p+1)%3];
                Vertex corner={0},last={0};
                for(int i=0;i<=sides;i++){
                    int m=i%sides;
                    Vec tangent=sub(mid[(m+1)%sides],mid[(m+sides-1)%sides]);
                    Vertex next=sample(r,mid[m],cross(sub(hi[m],lo[m]),tangent),(float)i/sides,v[p%3]*.91f);
                    if(i&&p){
                        emit(r,corner,previous[i],next,trousers,CLOTH);
                        emit(r,corner,next,last,trousers,CLOTH);
                    }
                    if(p)corner=previous[i];
                    previous[i]=last=next;
                }
            }
            n++;
        }
    }
}
static void leg(Rig *r,const LegPose *pose,float width,U32 trousers,int sides,const FibreBand *bands,int index){
    static const Section thigh[]={
        {-.112f,.025f,.037f,0},{0,.071f,.082f,-.004f},{.17f,.079f,.09f,-.005f},
        {.36f,.076f,.082f,-.001f},{.67f,.065f,.073f,.002f},{.9f,.056f,.061f,.004f},
        {1,.054f,.056f,.002f},{1.075f,.043f,.044f,0},{1.114f,.017f,.019f,0}
    };
    static const Section shin[]={
        {-.105f,.024f,.026f,0},{-.04f,.049f,.052f,0},{.09f,.054f,.056f,0},
        {.29f,.058f,.065f,-.008f},{.43f,.055f,.063f,-.009f},{.68f,.047f,.053f,-.005f},
        {.82f,.045f,.049f,0},{.877f,.049f,.052f,.002f},{.94f,.045f,.048f,0},
        {.984f,.046f,.05f,.002f},{.989f,.011f,.013f,0}
    };
    Vec hip=pose->hip,knee=pose->knee,ankle=pose->ankle;
    if(r->load.protect.kneel&&r->load.protect.side*knee.x>0)
        supportShadow(world(r,sub(knee,vec(0,0,.057f*width))),vec(-r->sn,r->cs,0),.049f*width,.059f*width);
    if(r->outfit){
        const Fabric *panel=r->outfit+LEG_PANEL+index;
        if(pose->kneeLoad)supportShadow(world(r,vec(knee.x,knee.y,0)),vec(-r->sn,r->cs,0),.055f*width,.061f*width);
        if(!r->detail){
            trouser(r,panel,hip,knee,thigh,COUNT(thigh),0,width,trousers,sides,bands?bands+SOFT_THIGH:NULL,pose);
            trouser(r,panel,knee,ankle,shin,COUNT(shin),1,width,trousers,sides,bands?bands+SOFT_CALF:NULL,pose);
        }
    }
    // The welt is flat on the ground. The vamp falls towards the toe box.
    static const Section upper[]={
        {.02f,.052f,.132f,.066f},{.032f,.053f,.132f,.066f},{.047f,.052f,.125f,.06f},
        {.061f,.05f,.108f,.047f},{.08f,.048f,.081f,.023f},{.107f,.046f,.061f,.005f},
        {.126f,.042f,.051f,.001f},{.136f,.033f,.036f,0}
    };
    static const Section sole[]={
        {0,.047f,.128f,.065f},{.004f,.055f,.135f,.066f},
        {.021f,.055f,.135f,.066f},{.025f,.052f,.132f,.066f}
    };
    // Rotate the entire shoe including its laces about the contact frame.
    Rig shoe=*r;
    shoe.origin=world(r,pose->sole);
    float yaw=pose->yaw*DEG,cs=cosine(yaw),sn=sine(yaw);
    shoe.cs=r->cs*cs-r->sn*sn;shoe.sn=r->cs*sn+r->sn*cs;
    shoe.nodCos=cosine(pose->pitch);shoe.nodSin=sine(pose->pitch);
    if(r->drop){
        shoe.basis=&r->drop->sample->shoe[index];
        shoe.nodCos=shoe.nodSin=0;
    }
    shoe.tiltCos=1;
    soleContact(&shoe,width);
    r=&shoe;
    Vec floor={0},up=vec(0,0,1);
    surface(r,floor,up,upper,COUNT(upper),width,0x513328,LEATHER,18,pose->cushion);
    surface(r,floor,up,sole,COUNT(sole),width,0x251e1b,SOLID,18,pose->cushion);
    if(r->detail>0)for(int i=0;i<4;i++){
        Vec lace=add(floor,vec(0,(.056f+.014f*i)*width,.105f-.008f*i-.5f*(pose->cushion[1]+pose->cushion[2])));
        for(int j=-1;j<=1;j+=2)
            line(r,lace,add(lace,vec(j*.026f*width,.006f,-.017f)),.002f,0x997356);
    }
}

static float bellFold(float delta,float width){
    float t=clamp(1-sq(delta/width),0,1);
    return t*t;
}
// Map each material point once. Identical displacements are used by the
// jacket, lapels, buttons and pockets, so trim cannot float above a fold.
static Vec coatOffset(const Anatomy *body,float c,float d,float z,float width){
    Vec move={0};
    if(z<1.045f)return coatMotion(body->coat,c,d,z,width);
    float side=c<0?-1.f:1.f,u=c*side;
    const Shoulder *q=body->shoulder+(side>0);
    Vec socket=q->socket;
    socket.z-=.001f*body->clavicleLift;
    float seam=mound(u-1,z-1.406f,.54f,.148f);
    float trap=mound(u-.76f,z-1.445f,.58f,.058f);
    float clavicle=trap*clamp(d,0,1);
    move=mul(socket,.79f*seam+.22f*trap);
    move.y+=clavicle*(.004f+.0018f*body->breath);
    move.z+=trap*.0055f*q->activation;
    // The coat bridges the spine and the sliding medial border. Its
    // contact peak moves with the blade instead of staying at a fixed UV.
    if(d<0&&u>.035f){
        Vec rest=vec(side*.100f,-.090f,1.332f);
        Vec blade=sub(scapulaPoint(q,side,rest),rest);
        float spread=.56f+side*blade.x*3.4f;
        float ridge=mound(u-spread,z-1.333f-blade.z,.44f,.108f)*(-d);
        move.x+=width*.33f*blade.x*ridge;
        move.y-=width*(.005f+.007f*q->activation)*ridge;
        move.z+=.45f*blade.z*ridge;
    }
    // Armpit compression and diagonal tension radiating into the back.
    // Use rest coordinates for the folds so that they do not swim with
    // a moving camera. Rate offsets keep the trailing edge softer on lift.
    float flank=mound(u-.83f,z-1.279f,.52f,.195f);
    float slack=mound(u-.70f,z-1.206f,.49f,.158f);
    float stretch=q->activation;
    float path=z-.23f*u-.012f*q->lag;
    float ridge=bellFold(path-1.134f,.034f)-.78f*bellFold(path-1.092f,.027f);
    float edge=bellFold(z-.12f*u-1.210f,.021f);
    float folds=flank*(.0012f+.0054f*stretch)*(ridge+.79f*edge);
    folds+=slack*(.0009f+.0036f*stretch)*sine(68*path+2.5f*d);
    float slackSide=d<0?.84f:1;
    move.x+=width*c*folds;
    move.y+=width*d*folds*slackSide;
    move.z+=.014f*stretch*flank+.006f*slack*stretch;
    if(body->field){
        Vec drift={0};
        for(int j=0;j<2;j++){
            const FibreBand *b=body->field->side[j];
            Vec chest=fibreOffset(&b[SOFT_COAT].skin,(1.44f-z)/.395f,c,d,.113f);
            Vec trapSlide=fibreOffset(&b[SOFT_TRAP].skin,(1.51f-z)/.22f,c,d,.067f);
            drift=add(drift,mul(add(chest,trapSlide),clamp(.5f+(j?1:-1)*c*2,0,1)));
        }
        move=add(move,vec(drift.x,drift.y,-drift.z));
    }
    return add(move,coatMotion(body->coat,c,d,z,width));
}
// Sample the actual coat profile so trim stays on the fabric when the
// jacket folds above the lap. u is signed lateral distance in half-widths.
static Vec jacketPoint(const Anatomy *body,Section s,float width,float u,float ease,int back){
    float y=root(1-u*u)*(back?-1:1);
    Vec p=vec(u*s.width*width,(y*s.depth+s.front)*width+ease*(back?-1:1),s.t);
    return clearThighs(body->coat,add(p,coatOffset(body,u,y,s.t,width)),y,width);
}
BOOL jacketTestCases(void){
    Anatomy pose={0};
    Vec origin={0};
    pose.shoulder[0]=shoulderAt(origin,1,-1,.115f,.32f,0);
    pose.shoulder[1]=shoulderAt(origin,1,1,.115f,.32f,0);
    Vec rest=coatOffset(&pose,.8f,-.6f,1.33f,1);
    Vec still=coatOffset(&pose,-.8f,-.6f,1.33f,1);
    Vec prev=rest;
    Beat b={1,0,GREET,12,84};
    for(int i=12;i<=84;i++){
        float u=reachAt(&b,(float)i);
        pose.shoulder[1]=shoulderAt(origin,1,1,.115f+u*1.22f,.32f+u,0);
        Vec p=coatOffset(&pose,.8f,-.6f,1.33f,1);
        Vec step=sub(p,prev),delta=sub(p,rest);
        Vec left=sub(coatOffset(&pose,-.8f,-.6f,1.33f,1),still);
        if(dot(left,left)>1e-12f||dot(step,step)>.00005f)return FALSE;
        if(i==48&&dot(delta,delta)<.0001f)return FALSE;
        if(i==84&&dot(delta,delta)>1e-12f)return FALSE;
        prev=p;
    }
    return TRUE;
}
static Vertex drape(Rig *r,const Anatomy *body,Section s,float width,float u,float ease){
    Vec p=jacketPoint(body,s,width,u,ease,0);
    return sample(r,p,vec(u,root(1-u*u)*s.width/s.depth,.27f),u,s.t);
}
// The sternoclavicular attachment follows the upper chest. The outer
// end of the clavicle rolls forward with the arm and rises with a shrug.
// Use one displacement for the sleeve socket and the coat above it.
static Vec restingSocket(const Rig *r,const Anatomy *body,float side){
    float forward=.001f*(body->sternumLift-3.5f);
    float sideLift=-side*(.007f*body->cervicalTurn+.012f*r->expression.roll);
    return vec(side*.0005f*(body->ribExpansion-2),
        .008f*r->seated+.56f*forward,.001f*body->clavicleLift+sideLift);
}
typedef struct {Vec elbow,wrist;float angle;} ArmPose;
// Inverse of world() for the stance and the leaning chest. Use the
// actual instance scales so a costume fitting cannot move the grip.
static Vec toLocal(const Rig *r,Vec point){
    Vec d=sub(point,r->origin);
    float inv=1/(r->cs*r->cs+r->sn*r->sn);
    float x=(d.x*r->cs+d.y*r->sn)*inv/r->scale.x;
    float y=(d.y*r->cs-d.x*r->sn)*inv/r->scale.y;
    float z=d.z/r->scale.z-.975f;
    if(r->lean){
        float h=(z+r->lean*y)*r->leanScale;
        y=(y-r->lean*z)*r->leanScale;z=h;
    }
    // Undo the trunk roll about the pelvis before solving either wrist.
    if(r->nodCos)return vec(x*r->tiltCos-z*r->tiltSin,y,.975f+z*r->tiltCos+x*r->tiltSin);
    return vec(x,y,.975f+z);
}
Vec fittedPoint(const BodyFit *fit,Vec p){
    return toLocal(fit->stance,world(fit->trunk,p));
}
// One two-link constraint for carrying a rigid grip or bracing a sleeve.
static ArmPose reachWrist(Vec socket,Vec goal,Vec pole,float angle){
    Vec span=sub(goal,socket),n=unit(span);
    const float a=.316f,b=.271f;
    float d=clamp(root(dot(span,span)),a-b+.001f,a+b-.0001f);
    float along=(a*a-b*b+d*d)/(2*d);
    Vec out=unit(sub(pole,mul(n,dot(n,pole))));
    Vec elbow=add(socket,add(mul(n,along),mul(out,root(clamp(a*a-along*along,0,a*a)))));
    return (ArmPose){elbow,add(socket,mul(n,d)),angle};
}
static ArmPose carry(Rig *r,Rig *base,Anatomy *body,ArmPose rest,int side,float width){
    const LoadPose *p=&r->load;
    float u=p->reach;
    if(!u)return rest;
    Shoulder *q=body->shoulder+(side>0);
    Vec idle=toLocal(base,world(r,rest.wrist));
    Vec target=loadWrist(p,side);
    // After unloading, pull the free wrist outside the knee. The contact
    // solver overrides this path only while planted or holding a partner.
    if(p->protect.side){
        float free=clamp((p->protect.age-.16f)/.70f,0,1);
        free*=free*(3-2*free);
        target.x+=side*.159f*free;
        target.y-=.073f*free;
        target.z+=.116f*free;
    }
    if(p->haul)target.z/=base->scale.z;
    // Approach a handle from the outside, clearing the table and rim
    // before closing the fingers. Keep both endpoints fixed in flight.
    float arc=4*u*(1-u);
    Vec wrist=mixV(idle,target,u);
    wrist.x+=side*arc*.065f;
    wrist.z+=arc*.126f;
    float raise=.95f*u-.42f*p->lift;
    float angle=rest.angle*(1-u)+raise;
    *q=shoulderAt(restingSocket(r,body,(float)side),width,(float)side,angle,
        .32f+.28f*u+1.29f*p->lift,0);
    q->activation=clamp(q->activation+.39f*p->effort,0,1);
    q->socket.z-=.005f*p->effort+.64f*p->compression;
    q->socket.y+=.023f*(u-p->lift);
    Vec socket=add(vec(.174f*side*width,-.002f,1.394f),q->socket);
    Vec goal=toLocal(r,world(base,wrist));
    Vec pole=mixV(sub(rest.elbow,socket),vec(side*.145f,-.28f,-.30f),u);
    // Swing the elbow outside the corresponding knee while squatting.
    // Keep the wrist and the two bone lengths fixed during that change.
    if(sharedGrip(p))pole.x+=side*(.59f+clamp(width-1,0,.2f))*p->squat*u;
    if(p->protect.side){
        Vec bend=sub(world(base,vec(side*.32f,-.42f,-.16f)),base->origin);
        float relax=clamp((p->protect.age-.16f)/.70f,0,1);
        pole=mixV(pole,sub(toLocal(r,add(world(r,socket),bend)),socket),relax*u);
    }
    return reachWrist(socket,goal,pole,angle);
}
// A released hand has two possible surfaces. One catches the floor
// outside the rail, the other meets the opposite palm above the case.
// Keep these targets in unscaled metres as the rib cage rolls and bends.
static ArmPose protectArm(Rig *r,const Rig *stance,Anatomy *body,ArmPose rest,int side,float width,ContactPatch *p){
    const Protection *g=&r->load.protect;
    BOOL floor=side==g->side;
    float u=floor?g->plant:g->join;
    if(!u)return rest;
    float push=floor?g->palmForce:root(g->shared*g->shared);
    float z=.522f+.072f*clamp((g->age-1.26f)/.76f,0,1);
    p->point=floor?vec(side*.405f,.307f,0):vec(side*.169f,TEAM_STAND,z);
    p->out=vec(0,0,!floor&&g->helper?-1.f:1.f);
    p->up=floor?vec(0,1,0):unit(vec(-side*.53f,1,0));
    Vec across=mul(cross(p->up,p->out),-(float)side);
    static const float lengths[]={.071f,.078f,.073f,.061f};
    for(int i=0;i<4;i++)for(int j=0;j<3;j++){
        float f=j==2?1:j==1?.54f:0;
        float height=j==2?.0076f:.0089f,along=.017f+f*lengths[i];
        if(!floor){
            // A diagonal palm contact leaves room for the distal joints
            // to curl past the edge of the partner's hand under load.
            float angle=(.21f+.053f*i+.65f*clamp(push/115,0,1))*u;
            float span=lengths[i]*clamp(f-.54f,0,1);
            along-=span*(1-cosine(angle));
            height-=span*sine(angle);
        }
        Vec axis=add(mul(across,(.027f-.018f*i)*(1+.23f*f)),mul(p->up,along));
        p->pads[i][j]=add(p->point,add(axis,mul(p->out,height)));
    }
    Shoulder *joint=body->shoulder+(side>0);
    joint->activation=clamp(joint->activation+push/340,0,1);
    joint->socket.y+=u*(floor?.016f:.032f);
    joint->socket.z-=(floor?.017f*u:0)+.000058f*push;
    Vec socket=add(vec(.174f*side*width,-.002f,1.394f),joint->socket);
    Vec wrist=add(p->point,sub(mul(p->out,.017f),mul(p->up,.049f)));
    Rig frame=*stance;frame.scale.z=1;
    Vec goal=mixV(toLocal(&frame,world(r,rest.wrist)),wrist,u);
    // Clear the metal handle and the near lip while changing contacts.
    float arc=4*u*(1-u);
    goal.z+=arc*(floor?.105f:.163f);
    goal.y-=arc*(floor?.083f:.041f);
    // Blend the desired elbow direction before projecting it onto the
    // plane normal to the arm. Reusing a solved elbow as a pole becomes
    // singular as the wrist arcs past the shoulder.
    Vec dir=mixV(vec(side*.32f,-.42f,-.16f),vec(side*.31f,-.09f,-.34f),u);
    Vec bend=sub(world(&frame,dir),frame.origin);
    Vec pole=sub(toLocal(r,add(world(r,socket),bend)),socket);
    float relax=clamp((g->age-.16f)/.70f,0,1);
    pole=mixV(sub(rest.elbow,socket),pole,clamp(relax+u,0,1));
    return reachWrist(socket,toLocal(r,world(&frame,goal)),pole,rest.angle);
}
// The palm and each phalanx use the wall's original material coordinates.
// Keep the target independent of the rotating chest and scaled neck.
static ArmPose wallArm(Rig *r,Rig *stance,ArmPose rest,Shoulder *joint,int side,float width,
                       const struct Recovery *f,ContactPatch *target){
    float k=(float)side,u=f->reach;
    Vec plane=f->hand;plane.z/=r->route->brace.height[0];
    *target=(ContactPatch){plane,vec(-k,0,0),vec(0,0,1)};
    static const float tips[]={.071f,.078f,.073f,.061f};
    for(int i=0;i<5;i++)for(int j=0;j<3;j++){
        float w=j*.5f;
        float spread=i==4?.024f+.041f*w:(.027f-.018f*i)*(1+.26f*w);
        float up=i==4?-.021f+.056f*w:.017f+tips[i]*w;
        float depth=(i==4?.014f:.010f)-.002f*clamp(f->normal/110,0,1);
        target->pads[i][j]=add(plane,vec(-k*depth,spread,up));
    }
    joint->activation=clamp(joint->activation+.48f*u+.002f*f->normal,0,1);
    joint->socket.z+=.036f*u;
    joint->socket.x+=k*.028f*u;
    Vec socket=add(vec(.174f*k*width,-.002f,1.394f),joint->socket);
    Vec wrist=add(plane,vec(-k*.017f,0,-.049f));
    Vec goal=toLocal(r,world(stance,wrist));
    Vec span=sub(goal,socket);
    Vec glide=mul(unit(span),u*clamp(root(dot(span,span))-.563f,0,.037f));
    socket=add(socket,glide);joint->socket=add(joint->socket,glide);
    goal=mixV(rest.wrist,goal,u);
    goal.z+=.065f*4*u*(1-u);
    Vec pole=mixV(sub(rest.elbow,socket),vec(k*.14f,-.22f,-.38f),u);
    return reachWrist(socket,goal,pole,rest.angle+(.97f-rest.angle)*u);
}
static ArmPose floorArm(Rig *r,Rig *stance,ArmPose rest,Shoulder *joint,int side,float width,
                        const struct Recovery *balance,ContactPatch *target){
    const Fall *f=&balance->fall;
    int k=side>0;
    float u=f->open[k],load=clamp(f->palm[k]/800,0,1);
    Vec up=turn(unit(vec(.22f*side,1,0)),f->turn);
    Vec across=mul(cross(up,vec(0,0,1)),-(float)side);
    Vec point=f->hand[k];
    *target=(ContactPatch){point,vec(0,0,1),up};
    static const float lengths[]={.071f,.078f,.073f,.061f,.048f};
    for(int i=0;i<5;i++)for(int j=0;j<3;j++){
        float v=j==1?.54f:j==2?1.f:0;
        float spread=i==4?.021f+.035f*v:(.027f-.018f*i)*(1+.42f*v);
        float along=(i==4?-.026f:.017f)+v*lengths[i];
        Vec finger=add(mul(across,spread),mul(up,along));
        finger.z=(i==4?.0135f:.009f)-.0012f*load;
        target->pads[i][j]=add(point,finger);
    }
    joint->activation=clamp(joint->activation+.44f*f->guard+.45f*load,0,1);
    joint->socket.y+=.032f*u-.016f*load;
    joint->compression+=.31f*load;
    Vec socket=add(vec(side*.174f*width,-.002f,1.394f),joint->socket);
    Vec wrist=sub(point,mul(up,.049f));
    float surface=handLimit(balance,k);
    wrist.z=.017f+clamp(f->height-surface,0,.6f);
    Vec goal=mixV(rest.wrist,toLocal(r,world(stance,wrist)),u);
    // Sweep around the outside of the thigh as the body rotates. Lift
    // the wrist by the finger span before closing the palm on the rise.
    float away=4*u*(1-u);
    goal.x=side*clamp(side*goal.x+.089f*away,.235f*clamp(away*1.45f,0,1),.95f);
    Vec clear=toLocal(stance,world(r,goal));
    float minimum=.017f+.18f*(1-u)+.057f*away;
    if(clear.z<minimum){
        clear.z=minimum;
        goal=toLocal(r,world(stance,clear));
    }
    Vec pole=mixV(sub(rest.elbow,socket),vec(.32f*side,-.33f,-.27f),u);
    return reachWrist(socket,goal,pole,rest.angle+(.91f-rest.angle)*u);
}
static ArmPose braceArm(Rig *r,Rig *stance,Anatomy *body,ArmPose rest,int side,float width,ContactPatch *target){
    const BraceState *q=&r->brace;
    Shoulder *joint=body->shoulder+(side>0);
    BOOL rear=r->action->action==HAUL;
    const Exchange *x=rear?NULL:exchangeAt(&r->route->brace,q->time);
    int sleeve=r->helping?side<0:side>0;
    const PadState *cloth=rear?&q->pad:x->sleeve+sleeve;
    BOOL table=rear&&!r->helping&&side<0&&q->reach>0;
    if(!r->helping&&!table){
        joint->rear=rear;
        joint->indent=rear?q->indent:cloth->skin+cloth->deep;
        if(!rear){
            joint->skinDepth=cloth->skin;
            joint->palm=cloth->palm;
            joint->shear=cloth->shear;
            joint->station=clamp(.137f-cloth->slip,.043f,.183f);
            if(x->balance.fall.open[side>0]>0)
                return floorArm(r,stance,rest,joint,side,width,&x->balance,target);
            if(x->balance.reach>0&&side*r->route->brace.wall>0)
                return wallArm(r,stance,rest,joint,side,width,&x->balance,target);
        }
        return rest;
    }
    float u=q->reach;
    if(!u)return rest;
    float angle=rest.angle+u*(1.25f-rest.angle);
    *joint=shoulderAt(restingSocket(r,body,(float)side),width,(float)side,angle,.43f+.76f*u,0);
    float load=clamp(x?x->hand[sleeve].normal/75:q->normal/150,0,1);
    joint->socket.y-=.021f*load;
    joint->socket.z-=.009f*load;
    joint->activation=clamp(joint->activation+.31f*load,0,1);
    if(x){
        const Motor *rotator=x->body[1].muscle+SHOULDER_L+(side>0);
        joint->activation=clamp(joint->activation+.23f*motorLevel(rotator),0,1);
    }
    Vec socket=add(vec(.174f*side*width,-.002f,1.394f),joint->socket);
    // Points supplied by the other actor are already in physical metres.
    // Convert them into this leaning trunk's material frame once.
    ContactPatch p=r->sleeves[side>0];
    Rig base=*stance;base.scale.z=1;
    Vec hit=toLocal(r,world(&base,p.point));
    Vec up=unit(sub(toLocal(r,world(&base,add(p.point,p.up))),hit));
    Vec out=sub(toLocal(r,world(&base,add(p.point,p.out))),hit);
    out=unit(sub(out,mul(up,dot(up,out))));
    *target=(ContactPatch){hit,out,up};
    for(int i=0;i<5;i++)for(int j=0;j<3;j++)
        target->pads[i][j]=toLocal(r,world(&base,p.pads[i][j]));
    float gap=table||(!rear&&directed(&r->route->brace))?0:clamp((rear?.137f:.158f)-q->travel+q->back,0,.14f);
    Vec wrist=add(hit,sub(mul(out,.017f+gap-cloth->palm*u),mul(up,.049f)));
    if(x&&(oblique(&r->route->brace)||r->route->brace.level)){
        Vec span=sub(wrist,socket);
        Vec glide=mul(unit(span),u*clamp(root(dot(span,span))-.562f,0,.037f));
        joint->socket=add(joint->socket,glide);
        socket=add(socket,glide);
    }
    Vec goal=mixV(rest.wrist,wrist,u);
    goal.x+=side*.056f*(4*u*(1-u));
    Vec pole=mixV(sub(rest.elbow,socket),vec(side*.17f,-.17f,-.31f),u);
    if(x){
        const Vec *angles=x->body[1].angle;
        Vec flex=sub(angles[ELBOW_L+(side>0)],angles[THORAX]);
        pole=turn(pole,u*flex.z/DEG);
        pole.y+=.13f*u*flex.x;
        pole.x-=.13f*u*flex.y;
    }
    return reachWrist(socket,goal,pole,angle);
}
// Solve before cutting the jacket: the armhole, lapel, skin and visible
// skeleton must all start with the same elbow angle and shoulder socket.
static ArmPose solveArm(const Rig *r,Anatomy *body,const BodyMotion *motion,
    float side,float width,float control,float velocity,float time,int fps,int frame){
    float gesture=side>0?r->greeting:0;
    float lagged=side>0?reachAt(r->action,frame-.072f*fps):0;
    ArmAngles swing=swingAngles(motion,side,control,gesture,lagged,r->seated,r->lean);
    float arm=swing.upper,fore=swing.fore,lap=r->seated*(1-gesture);
    if(side>0&&r->action&&r->action->action==GREET){
        float rate=reachAt(r->action,frame+.5f)-reachAt(r->action,frame-.5f);
        velocity+=1.22f*fps*rate;
    }
    Shoulder *q=body->shoulder+(side>0);
    float flare=motion->abduction[side>0];
    if(r->action&&r->action->action==STUMBLE&&!r->helping){
        const Exchange *x=exchangeAt(&r->route->brace,r->brace.time);
        float recoil=clamp(x->hand[side>0].normal/110,0,1);
        flare=directed(&r->route->brace)?clamp(.61f*recoil+.65f*motion->effort,0,1):clamp(r->brace.travel*4.2f,0,1);
        arm-=.23f*recoil;
        fore+=.52f*recoil;
        velocity+=x->body[0].momentum[SHOULDER_L+(side>0)].z*3;
        float lean=x->balance.fall.start?clamp(r->lean,-.8f,.82f):r->lean;
        arm+=(.115f+lean-arm)*flare;
        fore+=(.58f+lean-fore)*flare;
        const LinkSystem *links=x->body;
        const Vec *angles=links->angle;
        // Shift the voluntary pose as the free arm is recruited. Equal
        // activation on both sides stiffens the joint without raising it.
        const Motor *lift=links->muscle+SHOULDER_L+(side>0);
        const Motor *bend=links->muscle+ELBOW_L+(side>0);
        float flex=lift->positive.x-lift->negative.x;
        arm+=.66f*flex;
        fore+=.50f*flex+.86f*(bend->positive.x-bend->negative.x);
        flare=clamp(flare+.85f*side*(lift->negative.y-lift->positive.y),0,1.44f);
        arm+=clamp(angles[SHOULDER_L+(side>0)].x-angles[THORAX].x,-.25f,.25f);
        fore+=clamp(angles[ELBOW_L+(side>0)].x-angles[THORAX].x,-.32f,.32f);
    }
    *q=shoulderAt(restingSocket(r,body,side),width,side,arm,fore-arm,velocity*(1-lap));
    Vec blade=motion->blade[side>0];
    q->socket=add(q->socket,vec(-side*.26f*blade.x*width,blade.x*width,blade.y));
    q->rotation+=blade.z;
    q->protraction+=blade.x/.043f;
    if(motion->recruited){
        const MusclePair *tone=motion->limb[side>0];
        q->flexor=tone[0].front;q->extensor=tone[0].back;
        q->forearm=clamp(tone[1].front+tone[1].back,0,1);
    }
    if(motion->driven){
        const MusclePair *tone=motion->limb[side>0];
        float effort=.5f*(tone->front+tone->back);
        q->activation=clamp(q->activation+.72f*effort,0,1);
        q->socket.z+=.014f*effort;
        q->compression=clamp(q->compression+.23f*(tone[1].front+tone[1].back),0,1);
        if(r->action&&r->action->action==STUMBLE&&r->route&&r->route->brace.level){
            q->flexor=tone[0].front;q->extensor=tone[0].back;
            q->forearm=tone[1].front+tone[1].back;
        }
    }
    Vec socket=add(vec(side*.174f*width,-.002f,1.394f),q->socket);
    Vec humerus,radius;
    swingBones((ArmAngles){arm,fore},side,width,gesture,lap,flare,time,&humerus,&radius);
    Vec elbow=add(socket,humerus);
    return (ArmPose){elbow,add(elbow,radius),arm};
}
// Build the neck and the folded collar as separate continuous surfaces.
// Their irregular profiles need derivatives along both mesh directions.
typedef Vec NeckRing[40];
static Vec throatPoint(const NeckRing *neck,int n,int k,float z){
    int row=1;
    while(row<n-1&&neck[row][k].z<z)row++;
    Vec a=neck[row-1][k],b=neck[row][k];
    return mixV(a,b,clamp((z-a.z)/clamp(b.z-a.z,.0001f,.1f),0,1));
}
// Resolve a column before normals and the shared jaw boundary are emitted.
// The rolled hem presses a wider area than the inner edge. Constrain the
// return against the displaced throat; keep the outer turn proud of it.
static float seatCollar(NeckRing *neck,int n,NeckRing *roll,int rows,int k,Vec normal){
    float pressure=0,height=0;
    for(int j=rows-3;j<rows;j++){
        Vec p=roll[j][k],skin=throatPoint(neck,n,k,p.z);
        float overlap=clothDepth(FOLDED_EDGE,0)-dot(sub(p,skin),normal);
        if(overlap>pressure){pressure=overlap;height=p.z;}
    }
    float indent=clamp(.23f*pressure,0,.00185f);
    if(indent)for(int i=0;i<n;i++){
        Vec *p=&neck[i][k];
        *p=sub(*p,mul(normal,indent*mound(0,p->z-height,1,.026f)));
    }
    float thick=clothDepth(FOLDED_EDGE,indent);
    for(int j=0;j<rows;j++){
        Vec *p=&roll[j][k];
        Vec skin=throatPoint(neck,n,k,p->z);
        float target=thick*(1+clamp((rows-1-j)*.52f,0,1.36f));
        float push=target-dot(sub(*p,skin),normal);
        if(push>0)*p=add(*p,mul(normal,push));
    }
    return indent;
}
BOOL collarTest(void){
    static NeckRing neck[4],roll[5];
    Vec normal=vec(.6f,.8f,0);
    float peak=0;
    for(int q=-8;q<=8;q++){
        for(int j=0;j<4;j++)neck[j][0]=vec(.03f,.04f,.015f*j);
        for(int j=0;j<5;j++){
            float radius=.064f-.004f*j+.001f*q;
            roll[j][0]=vec(radius*.6f,radius*.8f,.015f+.002f*(4-j));
        }
        float indent=seatCollar(neck,4,roll,5,0,normal);
        if(indent>peak)peak=indent;
        if(indent>.001851f||sq(dot(neck[1][0],normal)-.05f+indent)>1.e-12f)return FALSE;
        for(int j=0;j<5;j++){
            Vec p=roll[j][0],skin=throatPoint(neck,4,0,p.z);
            if(dot(sub(p,skin),normal)<clothDepth(FOLDED_EDGE,indent)-1.e-6f)return FALSE;
        }
        if(q==8&&(indent||sq(dot(roll[4][0],normal)-.056f)>1.e-12f))return FALSE;
    }
    return peak>.0018f;
}
static void neckline(Rig *r,float width,float yaw,int sides,U32 skin,U32 shirt,int fabric,const Anatomy *body){
    static const Section neck[]={
        {1.453f,.071f,.064f,-.003f},{1.488f,.062f,.058f,-.002f},
        {1.505f,.056f,.055f,0},{1.52f,.051f,.053f,.001f},
        {1.535f,.046f,.051f,.003f},{1.543f,.044f,.050f,.004f},
        {1.551f,.043f,.050f,.005f},{1.559f,.042f,.050f,.006f},
        {1.567f,.042f,.051f,.007f},{1.575f,.042f,.051f,.008f},{1.584f,.043f,.052f,.009f},
        {1.598f,.046f,.055f,.011f},{1.624f,.050f,.055f,.013f}
    };
    static const Section collar[]={
        {1.450f,.079f,.070f,0},{1.468f,.082f,.073f,.002f},
        {1.479f,.077f,.072f,.002f},{1.487f,.071f,.069f,.001f},
        {1.496f,.067f,.066f,.001f},{1.504f,.065f,.064f,.001f},
        {1.511f,.066f,.065f,.001f},{1.516f,.064f,.064f,.002f},
        {1.523f,.063f,.064f,.003f},{1.53f,.062f,.063f,.003f},
        {1.534f,.060f,.061f,.003f},{1.536f,.056f,.058f,.003f},
        {1.535f,.051f,.054f,.003f},{1.532f,.046f,.050f,.003f},
        {1.526f,.043f,.047f,.003f}
    };
    static NeckRing throat[COUNT(neck)],rolls[COUNT(collar)];
    int levels=r->makeup?6:COUNT(neck);
    for(int cloth=0;cloth<=1;cloth++){
        int count=cloth?COUNT(collar):levels;
        NeckRing *rings=cloth?rolls:throat;
        for(int row=0;row<count;row++){
            Section s=cloth?collar[row]:neck[row];
            float spread=r->makeup?cervicalSpread(r->shape,width,s.t):0;
            for(int j=0;j<sides;j++){
                float a=2*PI*j/sides,c=cosine(a),d=sine(a);
                float h=clamp((s.t-1.485f)*8,0,1);
                float z=s.t,rx=s.width,ry=s.depth;
                float side=c<0?-1.f:1.f;
                const Shoulder *joint=body->shoulder+(side>0);
                Vec socket=joint->socket;
                float ax=c*rx*width,ay=0;
                // Carry the extra width into the turned-down hem. Keep
                // the anterior throat free for the moving larynx. The
                // same posterior muscle crest supports skin and collar.
                float trap=mound(c*side-.84f,s.t-1.489f,.49f,.054f)*clamp(.54f-d,0,1);
                float support=trap*(.0016f+.0034f*joint->activation+.0022f*joint->compression);
                rx+=spread+support;
                ry+=.22f*spread+support;
                z+=.72f*support;
                if(cloth){
                    // Lower the front roll under the chin and let
                    // each diagonal fold flatten as it turns inward.
                    float roll=clamp((s.t-1.462f)*16,0,1);
                    z+=roll*(-.009f*d-.004f+.0021f*sine(3*a+.42f));
                    float wrinkle=.0016f*sine((s.t-1.49f)*142+2.6f*c+.9f*d)*
                        mound(0,s.t-1.504f,1,.029f);
                    rx+=wrinkle;ry+=wrinkle;
                    z+=.00078f*body->clavicleLift*(1-.31f*roll);
                    ry+=.00052f*(body->ribExpansion-2)*clamp(d,0,1);
                    float fold=roll*(1-roll);
                    z+=.32f*socket.z*c*c+.0028f*fold*sine(4*a-1.2f);
                    ay=.0013f*(body->breath-.5f)+.25f*socket.y*c*c;
                    rx+=.003f*fold*cosine(4*a+3*roll);
                    ry+=.003f*fold*cosine(4*a+3*roll);
                }else{
                    // The sternomastoids run back towards the ears.
                    // The lower insertion stays fixed during a turn.
                    float phase=a-yaw*h;
                    float follow=h*h*(3-2*h);
                    float axisShift=(s.t-1.594f)*follow;
                    ax+=axisShift*r->expression.roll;
                    ay-=axisShift*r->expression.pitch;
                    ay+=.0015f*(body->breath-.5f)*(1-follow);
                    z+=.001f*body->clavicleLift*(1-follow)+
                        follow*(.003f*(body->breath-.5f)/.43f+.0016f*body->inhale);
                    z+=follow*(d*s.depth*r->expression.pitch-c*s.width*r->expression.roll);
                    float muscle=cosine(phase);
                    float ridge=mound((muscle<0?-muscle:muscle)-.11f-.92f*h,h-.48f,.31f,.56f);
                    float lift=.001f*body->larynxLift;
                    float larynx=mound(muscle,s.t-1.551f-.72f*lift,.34f,.019f)*clamp(d,0,1);
                    z+=.28f*lift*larynx;
                    ry+=(.0031f+.27f*lift)*larynx;
                    float tension=clamp(1-1.17f*yaw*muscle,.70f,1.31f);
                    rx+=.0041f*ridge*tension;
                    ry+=.0042f*ridge*tension;
                    float fascia=mound(c-side*(.33f+.46f*h),s.t-1.554f,.21f,.046f)*clamp(d,0,1);
                    ry+=fascia*(.0024f+.0018f*body->inhale+.0012f*body->swallow)*tension;
                    // A local pulse under the neck muscle, damped as
                    // the overlying tissue tightens on a swallow.
                    ry+=.00036f*fascia*body->pulse*(1-.55f*body->swallow);
                    rx+=.0014f*fascia;
                    ry+=.0015f*body->jaw*mound(c,s.t-1.578f,.60f,.022f)*clamp(d,0,1);
                }
                Vec point=vec(ax+c*(rx-s.width)*width,(s.front+d*ry)*width+ay,z);
                if(!cloth)point=add(point,neckStretch(joint,side,c*side,s.t));
                rings[row][j]=point;
            }
        }
    }
    for(int k=0;k<sides;k++){
        float a=2*PI*k/sides;
        seatCollar(throat,levels,rolls,COUNT(rolls),k,vec(cosine(a),sine(a),0));
    }
    Vertex previous[41];
    for(int cloth=0;cloth<=1;cloth++){
        int count=cloth?COUNT(collar):levels;
        NeckRing *rings=cloth?rolls:throat;
        Vertex *base=!cloth&&r->makeup?beginCervical(r->makeup,sides):NULL;
        for(int i=0;i<count;i++){
            Vec *curr=rings[i],*lo=rings[maxI(0,i-1)],*hi=rings[minI(i+1,count-1)];
            Vertex last={0},prev={0};
            for(int j=0;j<=sides;j++){
                int k=j%sides;
                Vec tangent=sub(curr[(k+1)%sides],curr[(k+sides-1)%sides]);
                Vec normal=cross(tangent,sub(hi[k],lo[k]));
                float u=(float)j/sides;
                Vec out;
                Vertex v=sampleSurface(r,curr[k],normal,u,curr[k].z*.8f,&out);
                int material=cloth?fabric:r->makeup?NECK_MAP:SOLID;
                if(material==NECK_MAP){v.u=cosine(2*PI*u);v.v=sine(2*PI*u);v.bounce=curr[k].z*1000;}
                if(base&&i==count-1&&j<sides){
                    base[j]=v;
                    cervicalNormal(r->makeup,j,out,FALSE);
                }
                if(i&&j){
                    emit(r,last,previous[j],v,cloth?shirt:skin,material);
                    emit(r,last,v,prev,cloth?shirt:skin,material);
                }
                if(i)last=previous[j];
                previous[j]=prev=v;
            }
        }
    }
}
Vec coatVertex(const Anatomy *body,CoatCut s,float width,float angle){
    float c=cosine(angle),d=sine(angle);
    float ease=clamp((1.03f-s.t)*4,0,.38f);
    float wrinkle=1+.008f*sine(6*angle+7*s.t);
    Vec rest=vec(c*s.width*width*wrinkle,
        (s.front+d*s.depth*(1+ease*c*c)*wrinkle)*width,s.t);
    return clearThighs(body->coat,add(rest,coatOffset(body,c,d,s.t,width)),d,width);
}
// Interpolate in rest coordinates. Subdivide only near the armhole and
// upper back. Three rolling rings suffice to differentiate the final cloth.
static void jacketMesh(Rig *r,const Anatomy *body,const Section *p,int count,float width,U32 coat,int sides){
    enum { MAX_SIDES=56 };
    static Vec ring[3][MAX_SIDES];
    Vertex row[MAX_SIDES+1];
    float heights[3];
    int n=0;
    for(int i=0;i<count;i++){
        Section a=p[i],b=p[minI(i+1,count-1)];
        int steps=1;
        if((body->coat||a.t>=1.04f)&&r->detail){
            float pitch=r->detail==2?.010f:.022f;
            steps=limit((int)((b.t-a.t)/pitch+.79f),1,8);
        }
        for(int k=0;k<steps;k++){
            float v=(float)k/steps;
            Section s={a.t+(b.t-a.t)*v,a.width+(b.width-a.width)*v,
                a.depth+(b.depth-a.depth)*v,a.front+(b.front-a.front)*v};
            heights[n%3]=s.t;
            for(int j=0;j<sides;j++){
                float angle=2*PI*j/sides;
                ring[n%3][j]=coatVertex(body,s,width,angle);
            }
            for(int pass=n-1;pass<=n-1+(i==count-1);pass++){
                if(pass<0)continue;
                Vec *mid=ring[pass%3],*lo=ring[maxI(pass-1,0)%3],*hi=ring[minI(pass+1,n)%3];
                Vertex prev={0},last={0};
                for(int j=0;j<=sides;j++){
                    int x=j%sides;
                    Vec du=sub(mid[(x+1)%sides],mid[(x+sides-1)%sides]);
                    Vec normal=cross(du,sub(hi[x],lo[x]));
                    Vertex next=sample(r,mid[x],normal,(float)j/sides,heights[pass%3]*2);
                    if(pass&&j){
                        emit(r,last,row[j],next,coat,CLOTH);
                        emit(r,last,next,prev,coat,CLOTH);
                    }
                    if(pass)last=row[j];
                    row[j]=prev=next;
                }
            }
            n++;
        }
    }
}
static void tailor(Rig *r,int longHair,float width,U32 coat,U32 trim,U32 pants,int sides,float yaw,
                   Anatomy *body,Rig *stance,const BodyMotion *motion,const ArmPose *arms){
    Fabric *panel=NULL;
    if(r->outfit){
        panel=allocate(sizeof *panel);
        *panel=r->outfit[JACKET_PANEL];
        // The lumbar field already removes the chest lean at the hem.
        // Test trouser clearance in the unbent pelvic frame.
        panel->lean=0;
        const Vertebra *base=r->spine->joint;
        for(int j=0;j<2;j++){
            const LegPose *leg=motion->leg+j;
            Vec hip=toLocal(r,world(stance,leg->hip));
            Vec knee=toLocal(r,world(stance,leg->knee));
            panel->hip[j]=add(vec(0,0,vertebraHeight(0)),projectAxes(&base->axes,sub(hip,base->center)));
            panel->thigh[j]=projectAxes(&base->axes,unit(sub(knee,hip)));
        }
        body->coat=panel;
    }
    // Pelvis and jacket fold independently. Keep the seat of the trousers
    // in contact with the cushion instead of flaring the coat over the legs.
    static const Section seat[]={
        {.851f,.052f,.045f,-.024f},{.863f,.112f,.081f,-.017f},
        {.894f,.152f,.104f,-.008f},{.96f,.163f,.113f,-.003f},
        {1.014f,.149f,.098f,0},{1.062f,.118f,.088f,0}
    };
    static const Section torso[]={
        {.916f,.186f,.143f,.001f},{.924f,.186f,.143f,.001f},{.963f,.181f,.135f,0},
        {1.019f,.161f,.112f,-.002f},{1.095f,.148f,.105f,-.004f},{1.14f,.153f,.11f,0},
        {1.19f,.154f,.107f,0},{1.256f,.169f,.117f,0},{1.317f,.18f,.124f,.002f},
        {1.364f,.19f,.116f,0},{1.406f,.195f,.103f,-.004f},{1.444f,.181f,.090f,-.005f},
        {1.463f,.143f,.077f,-.005f},{1.486f,.074f,.061f,-.002f},{1.49f,.04f,.045f,0}
    };
    Vec base=vec(0,0,0),up=vec(0,0,1);
    if(!r->detail)sweep(r,base,up,seat,COUNT(seat),width,pants,CLOTH,sides);
    Section fitted[COUNT(torso)];
    for(int j=0;j<COUNT(torso);j++){
        Section s=torso[j];
        if(longHair){
            s.width+=.014f*mound(0,s.t-.94f,1,.135f)-.012f*mound(0,s.t-1.125f,1,.117f);
            s.front+=.009f*mound(0,s.t-1.304f,1,.115f);
        }
        if(j<4){
            s.t+=r->seated*(j<2?.092f:j==2?.07f:.037f);
            s.depth+=r->seated*(j<2?-.008f:-.002f);
            s.width-=r->seated*(j<2?.02f:.009f);
        }
        fitted[j]=s;
    }
    // Round off the shoulder cap, then ease into the trapezius above
    // the clavicle. Keep the original lapel anchors on the coat.
    Section back[COUNT(torso)+4];
    int used=0;
    for(int j=0;j<COUNT(torso);j++){
        if(j==11)back[used++]=(Section){1.428f,.193f,.096f,-.005f};
        if(j==12)back[used++]=(Section){1.456f,.162f,.083f,-.005f};
        if(j==13){
            back[used++]=(Section){1.470f,.116f,.073f,-.004f};
            back[used++]=(Section){1.478f,.091f,.067f,-.003f};
        }
        back[used++]=fitted[j];
    }
    // Drive both the coat and the lapel anchors from the same rib cage.
    for(int pass=0;pass<2;pass++){
        Section *profile=pass?fitted:back;
        int count=pass?COUNT(fitted):used;
        for(int j=0;j<count;j++){
            Section *s=profile+j;
            float chest=mound(0,s->t-1.275f,1,.202f);
            float belly=mound(0,s->t-1.112f,1,.154f);
            float shoulder=mound(0,s->t-1.41f,1,.16f);
            s->width+=.0009f*(body->ribExpansion-2)*chest;
            s->depth+=.00043f*(body->sternumLift-3.5f)*chest;
            s->front+=.00049f*(body->sternumLift-3.5f)*chest+
                .00027f*(body->diaphragmDrop-7.5f)*belly;
            s->t+=.001f*body->clavicleLift*shoulder+.00048f*(body->sternumLift-3.5f)*chest;
        }
    }
    if(r->detail){
        BodyFit fit={r,stance,motion,body,back,used,width};
        for(int k=0;k<2;k++){
            Vec socket=vec((k?1:-1)*.174f*width,-.002f,1.394f);
            fit.arm[k].shoulder=add(socket,body->shoulder[k].socket);
            fit.arm[k].elbow=arms[k].elbow;fit.arm[k].wrist=arms[k].wrist;
        }
        fittedBody(&fit,coat,trim,pants);
    }else jacketMesh(r,body,back,used,width,coat,sides+6);
    U32 shirt=longHair?0xc3ad92:0x323e48;
    U32 skin=r->shape->skin?mixColor(r->shape->skin,0x452917,36):(longHair?0xd5a180:0xba8565);
    neckline(r,width,yaw,r->headDetail==2?40:sides,skin|SKIN,shirt,longHair?RIB:CLOTH,body);
    U32 facing=mixColor(coat,trim,197),thread=mixColor(coat,trim,109);
    for(int i=1;i<=13;i++){
        Section p=fitted[i-1],q=fitted[i];
        line(r,jacketPoint(body,p,width,0,.001f,1),jacketPoint(body,q,width,0,.001f,1),.0014f,thread);
        if(i<8){
            line(r,jacketPoint(body,p,width,-.065f,.001f,0),jacketPoint(body,q,width,-.065f,.001f,0),.002f,trim);
            if(i>=3&&i%2==1)oval(r,jacketPoint(body,q,width,.036f,.003f,0),
                vec(.007f,.004f,.007f),0xb9884b|METAL,SOLID,8,4);
        }
        for(int k=-1;k<=1;k+=2){
            if(i==3||i==4){
                float a=i==3?.47f:.65f,b=i==3?.65f:.73f;
                line(r,jacketPoint(body,p,width,k*a,.002f,0),jacketPoint(body,q,width,k*b,.002f,0),.004f,trim);
            }
            if(i<8)continue;
            const float inside[]={0,.135f,.224f,.285f,.367f,.444f,.612f};
            const float outside[]={.03f,.376f,.554f,.507f,.615f,.584f,.751f};
            int j=i-8;
            // Follow the chest in narrow strips, including the inset shirt.
            Vertex a=drape(r,body,p,width,0,.005f),b=drape(r,body,q,width,0,.005f);
            for(int m=0;m<=3;m++){
                float v=m/3.f;
                float x=inside[j]+v*(outside[j]-inside[j]);
                float y=inside[j+1]+v*(outside[j+1]-inside[j+1]);
                Vertex c=drape(r,body,p,width,k*x,.007f+.002f*v);
                Vertex d=drape(r,body,q,width,k*y,.007f+.002f*v);
                U32 color=m?facing:shirt;
                int fabric=m||!longHair?CLOTH:RIB;
                emit(r,a,c,d,color,fabric);emit(r,a,d,b,color,fabric);
                if(m==3){
                    Vec start=jacketPoint(body,p,width,k*x,.009f,0);
                    Vec end=jacketPoint(body,q,width,k*y,.009f,0);
                    line(r,start,i==13?mixV(start,end,.76f):end,.0017f,trim);
                }
                a=c;b=d;
            }
        }
    }
    body->coat=NULL;
    release(panel);
}
// Capture and render run exactly the same joint solver. In capture mode
// record the joint frames before tailoring and skip all costume geometry.
static Vec floorLocal(Vec p,float height){return vec(p.x,p.y,p.z/height);}
static Vec trunkLocal(const DropSample *f,Vec point,float height){
    Vec hip=mixV(f->pos[D_HIP],f->pos[D_HIP+1],.5f);
    Vec q=projectAxes(&f->torso,sub(point,hip));
    return vec(q.x,q.y,.961f+q.z/height);
}
static void fallingLegs(BodyMotion *m,const DropSample *f,float height){
    m->center=floorLocal(mixV(f->pos[0],f->pos[1],.5f),height);
    m->effort=f->guard;
    for(int k=0;k<2;k++){
        LegPose *l=&m->leg[k];
        *l=(LegPose){0};
        l->hip=floorLocal(f->pos[D_HIP+k],height);
        l->knee=floorLocal(f->pos[D_KNEE+k],height);
        l->ankle=floorLocal(f->pos[D_ANKLE+k],height);
        l->sole=floorLocal(sub(f->pos[D_ANKLE+k],mul(f->shoe[k].up,.092f*height)),height);
        l->flight=f->pad[D_TOE+k].force+f->pad[D_ANKLE+k].force>0?0.f:1.f;
        l->thighDrive=clamp(f->guard*.52f+f->pad[D_HIP+k].skin*27,0,1);
        l->calfDrive=clamp(f->guard*.35f+f->pad[D_KNEE+k].skin*46,0,1);
    }
}
// Express the gait rig in the contact mesh's metric frame. The same
// pelvis, armholes, cuffs and neck rings persist across the hand-off.
// Keep the original walking IK for the fingers, shoes, gaze and footing.
static Vec shellPoint(const Rig *stance,Vec position,float height){
    Vec v=toLocal(stance,position);
    v.z*=height;return v;
}
static void walkingShell(Rig *r,Rig *stance,const BodyMotion *motion,const Anatomy *body,
                         const ArmPose *arm,float w,float h,float breath,int frame,U32 coat,U32 trim,
                         U32 trousers,U32 skin,U32 shirt){
    static DropMap map;
    DropSample *f=&map.snapshot;
    memset(f,0,sizeof *f);
    map.sample=f;map.scene.width=w;map.scene.height=h;map.scene.cue.routed=1;
    const WalkFrame *walk=walkAt(&r->route->walk,frame-r->action->first);
    f->field=walk->body.field;f->guard=walk->startle;
    fitDrape(f,&walk->garment);
    Vec *p=f->pos;
    for(int k=0;k<2;k++){
        float side=k?1.f:-1.f;
        Vec socket=add(vec(side*.174f*w,-.002f,1.394f),body->shoulder[k].socket);
        p[D_SHOULDER+k]=shellPoint(stance,world(r,socket),h);
        p[D_ELBOW+k]=shellPoint(stance,world(r,arm[k].elbow),h);
        p[D_WRIST+k]=shellPoint(stance,world(r,arm[k].wrist),h);
        Vec fore=unit(sub(p[D_WRIST+k],p[D_ELBOW+k]));
        p[D_HAND+k]=add(p[D_WRIST+k],mul(fore,.105f*h));
        const LegPose *l=motion->leg+k;
        p[D_HIP+k]=l->hip;p[D_KNEE+k]=l->knee;p[D_ANKLE+k]=l->ankle;
        p[D_HIP+k].z*=h;p[D_KNEE+k].z*=h;p[D_ANKLE+k].z*=h;
        float c=cosine(l->pitch),s=sine(l->pitch);
        p[D_TOE+k]=add(p[D_ANKLE+k],turn(vec(0,c*.163f*w+s*.055f*h,s*.163f*w-c*.055f*h),l->yaw));
    }
    Vec hip=mixV(p[0],p[1],.5f),shoulder=mixV(p[2],p[3],.5f);
    Vec up=unit(sub(shoulder,hip));
    Vec across=add(sub(p[3],p[2]),sub(p[1],p[0]));
    Vec view=unit(cross(up,across));
    f->torso=(Axes){cross(view,up),view,up};
    Vec centre=add(hip,mul(up,.317f*h));
    p[D_CHEST]=add(centre,mul(view,.064f*w));p[D_BACK]=sub(centre,mul(view,.066f*w));
    Vec neck=shellPoint(stance,world(r,vec(0,.032f,1.553f+.003f*breath+.0016f*r->expression.inhalation)),h);
    float yaw=motion->twist*.27f+motion->neckYaw+body->shoulderTurn+body->cervicalTurn+r->expression.restTurn;
    float pitch=motion->headPitch+r->expression.pitch;
    Vec right=vec(cosine(yaw),sine(yaw),0),front=vec(-right.y,right.x,0);
    Vec headUp=add(vec(0,0,cosine(pitch)),mul(front,-sine(pitch)));
    f->head=(Axes){right,cross(headUp,right),headUp};
    p[D_HEAD]=add(neck,add(mul(headUp,.113f*h),mul(f->head.front,-.016f)));
    Rig dress=*stance;
    dress.drop=&map;
    continuousBody(&dress,breath,coat,trim,trousers,skin,shirt);
}
static __declspec(noinline) void articulateBody(Rig *r,const Object *o,Pose pose,int frame,int fps,
        StudyPose *study,ContactPatch *contacts,ArmPose *arms,Rig *stance){
    // Appearance is part of the asset and independent of its instance ID.
    int longHair=o->appearance,sides=r->detail==2?20:r->detail?14:10;
    U32 skin=(longHair?0xeaba96:0xd39c77)|SKIN,hair=longHair?0x462a22:0x281f1c;
    const Shape *shape=r->shape;
    if(shape->skin)skin=shape->skin|SKIN;
    if(r->makeup)skin=r->makeup->skin|SKIN;
    if(shape->hair)hair=shape->hair;
    U32 coat=r->makeup?o->color:mixColor(o->color,0x503e34,60),trim=mixColor(coat,0x191e23,108);
    U32 trousers=longHair?0x33353c:0x364352;
    if(shape->pants)trousers=shape->pants;
    float width=shape->build?.96f*ratio(shape->build):(longHair?.91f:1);
    float height=shape->height?shape->height/180.f:(longHair?.949f:1);
    BodyMotion motion=bodyMotion(o,pose,r->action,r->route,frame,fps,width,height,r->seated,r->cushion);
    const PoseCorrection *fix=&r->correction;
    const DropSample *drop=r->drop?r->drop->sample:NULL;
    if(drop){
        correctMotion(&motion,fix);
        fallingLegs(&motion,drop,height);
        r->envelope=!study;
        if(!study){
            static const int parts[]={D_HIP,D_HIP+1,D_SHOULDER,D_SHOULDER+1,D_CHEST,D_HEAD,
                D_ELBOW,D_ELBOW+1,D_HAND,D_HAND+1,D_KNEE,D_KNEE+1};
            Vec forward=vec(-r->sn,r->cs,0);
            for(int j=0;j<COUNT(parts);j++){
                int i=parts[j];
                float radius=drop->pad[i].radius;
                Vec base=drop->pos[i];
                base.z=clamp(base.z-radius,0,4);
                if(base.z>.145f)continue;
                supportShadow(world(r,base),forward,radius*.92f,radius*1.32f);
            }
        }
    }
    r->scale.z*=height;
    r->load=motion.load;
    *stance=*r;
    if(r->load.kind&&!study&&!r->load.haul)loadProps(stance);
    BOOL skid=r->action&&r->action->action==HAUL&&skidding(r->route);
    BOOL brace=braceMember(r->action,o->id)||skid;
    BOOL sleeveContact=brace&&!r->helping&&(skid||r->brace.reach>0||r->brace.normal>0);
    BOOL shared=!study&&r->action&&r->action->action==WALK_TO&&r->route&&r->route->walk.interrupted;
    BOOL dress=!drop&&!shared&&(!study||sleeveContact);
    BOOL exchange=braceMember(r->action,o->id)&&r->route->brace.level;
    FibreField *scratch=NULL;
    const FibreField *field=NULL;
    PoseTrace *trace=dress&&!r->load.kind?allocate(sizeof *trace):NULL;
    if(!drop&&(!exchange||trace)){
        FibreField *local=study?&study->field:(scratch=allocate(sizeof *scratch));
        poseFibres(local,trace,r,o,pose,&motion,frame,fps,width,height);
        field=local;
    }else if(!drop)correctMotion(&motion,fix);
    if(exchange)field=&exchangeAt(&r->route->brace,r->brace.time)->body[r->helping!=0].field;
    if(drop)field=&drop->field;
    r->tissue=field;
    Fabric *outfit=NULL;
    if(dress){
        outfit=allocate(GARMENT_PANELS*sizeof *outfit);
        if(trace)poseOutfit(outfit,trace,field,width,height,motion.fold);
        else solveOutfit(outfit,&r->load,field,width,height);
    }
    release(trace);
    r->outfit=outfit;
    if(study){
        // The anatomical inspector can outlive the exchange cache slot.
        study->hasField=field!=NULL;
        if(!field)memset(&study->field,0,sizeof study->field);
        else if(field!=&study->field)study->field=*field;
        r->tissue=field?&study->field:NULL;
        study->motion=motion;
        study->width=width;study->height=height;
        for(int j=0;j<2;j++){
            LegPose *q=&study->motion.leg[j];
            q->hip=world(r,q->hip);q->knee=world(r,q->knee);
            q->ankle=world(r,q->ankle);q->sole=world(r,q->sole);
        }
    }else for(int j=0;j<2;j++)leg(r,motion.leg+j,width,trousers,sides,field?field->side[j]:NULL,j);
    r->origin=world(r,sub(motion.center,vec(0,0,.975f)));
    Anatomy organs=anatomyAt(&r->expression,frame,fps,longHair);
    organs.field=field;
    float twist=motion.twist+.067f*r->greeting,chestTurn=twist+organs.shoulderTurn;
    float cs=cosine(chestTurn),sn=sine(chestTurn);
    float original=r->cs;
    r->cs=original*cs-r->sn*sn;r->sn=original*sn+r->sn*cs;

    // Keep the head level and the feet planted as the upper body leans in.
    float time=(float)frame/fps;
    float breath=(organs.breath-.5f)/.43f;
    r->lean=motion.lean-fix->pitch+r->seated*((longHair?.067f:.115f)+.012f*breath+.009f*r->speech)-.022f*r->greeting;
    r->leanScale=1/root(1+sq(r->lean));
    float trunkRoll=motion.load.brace+motion.roll+fix->roll;
    if(trunkRoll){
        // Carry the rib cage, both sockets and the coat together. The
        // stance frame, feet and grip targets remain in world space.
        r->pivot=vec(0,0,.975f);
        r->nodSin=0;r->nodCos=1;
        r->tiltSin=sine(trunkRoll);r->tiltCos=cosine(trunkRoll);
    }
    if(drop){
        r->basis=&drop->torso;
        r->cs=stance->cs;r->sn=stance->sn;r->lean=0;r->leanScale=1;r->nodCos=0;
        Vec centre=mixV(drop->pos[0],drop->pos[1],.5f);
        r->origin=world(stance,floorLocal(sub(centre,mul(drop->torso.up,.961f*height)),height));
    }
    float turnTo=organs.shoulderTurn+organs.cervicalTurn;
    float velocity=0;
    if(!r->action&&o->count>1){
        // Ignore held keys and cuts: an instantaneous edit has no impulse.
        for(int i=1;i<o->count;i++){
            const Key *a=o->keys+i-1,*b=a+1;
            if(a->hold||frame<=a->frame||frame>=b->frame)continue;
            float ramp=clamp(12.f*minI(frame-a->frame,b->frame-frame)/fps,0,1);
            velocity=(b->pose.pose-a->pose.pose)*DEG*fps*ramp/(b->frame-a->frame);
        }
    }
    BOOL table=skid&&!r->helping&&r->brace.reach>0;
    for(int i=0;i<2;i++){
        float side=i?1.f:-1.f;
        arms[i]=solveArm(r,&organs,&motion,side,width,pose.pose*DEG,side*velocity,time,fps,frame);
        if(liftingHand(&r->load,i?1:-1))
            arms[i]=carry(r,stance,&organs,arms[i],i?1:-1,width);
        if(brace)arms[i]=braceArm(r,stance,&organs,arms[i],i?1:-1,width,contacts+i);
        if(r->load.protect.side)arms[i]=protectArm(r,stance,&organs,arms[i],i?1:-1,width,contacts+i);
        if(drop){
            arms[i].elbow=trunkLocal(drop,drop->pos[D_ELBOW+i],height);
            arms[i].wrist=trunkLocal(drop,drop->pos[D_WRIST+i],height);
            Shoulder *shoulder=&organs.shoulder[i];
            shoulder->socket=sub(trunkLocal(drop,drop->pos[D_SHOULDER+i],height),vec(.174f*side*width,-.002f,1.394f));
            shoulder->activation=drop->guard;
            shoulder->compression=clamp(drop->pad[D_SHOULDER+i].skin*58,0,1);
        }else if(fix->arms&(1<<i)){
            arms[i].elbow=toLocal(r,world(stance,fix->elbow[i]));
            arms[i].wrist=toLocal(r,world(stance,fix->wrist[i]));
        }
    }
    if(r->makeup&&!study)for(int i=0;i<2;i++){
        const Shoulder *q=organs.shoulder+i;
        cervicalLoad(r,width,i,q->socket,q->activation,q->compression);
    }
    float restTurn=r->timeline?r->expression.restTurn:.045f*sine(time*1.81f);
    float cervical=organs.cervicalTurn-.73f*twist+restTurn;
    if(study){
        if(!drop)poseSpine(&study->spine,&motion,r,chestTurn,cervical);
        memcpy(study->shoulder,organs.shoulder,sizeof study->shoulder);
        study->trunk=*r;
        study->trunk.scale.x=study->trunk.scale.y=width;
        study->trunk.outfit=NULL;
    }else if(drop)continuousBody(stance,breath,coat,trim,trousers,skin,longHair?0xc3ad92:0x323e48);
    else if(shared)walkingShell(r,stance,&motion,&organs,arms,width,height,breath,frame,coat,trim,trousers,
        skin,longHair?0xc3ad92:0x323e48);
    else{
        Spine *spine=allocate(sizeof *spine);
        poseSpine(spine,&motion,r,chestTurn,cervical);
        r->spine=spine;
        tailor(r,longHair,width,coat,trim,trousers,sides,cervical,&organs,stance,&motion,arms);
        r->spine=NULL;
        release(spine);
    }
    if(r->load.haul)stance->scale.z=1;
    for(int side=-1;side<=1;side+=2){
        float k=(float)side;
        ArmPose armPose=arms[side>0];
        float arm=armPose.angle;
        Vec elbow=armPose.elbow,wrist=armPose.wrist;
        Vec swing=motion.run?mul(unit(sub(wrist,elbow)),motion.run):vec(0,0,0);
        const Shoulder *joint=organs.shoulder+(side>0);
        Vec shoulder=add(vec(k*.174f*width,-.002f,1.394f),joint->socket);
        ContactPatch *patch=((table&&side<0)||r->helping)&&r->brace.reach>0?contacts+(side>0):NULL;
        BOOL support=r->load.protect.side&&contacts[side>0].out.z!=0;
        BOOL floor=brace&&!skid&&!r->helping&&contacts[side>0].out.z==1;
        BOOL anchored=floor||(brace&&!skid&&!r->helping&&r->route->brace.wall*side>0&&contacts[side>0].out.x!=0);
        if(anchored){
            const struct Recovery *balance=&exchangeAt(&r->route->brace,r->brace.time)->balance;
            stance->brace.reach=floor?balance->fall.open[side>0]:balance->reach;
            stance->brace.indent=0;
            if(floor&&!study&&balance->fall.palm[side>0]>0)
                supportShadow(world(stance,contacts[side>0].point),contacts[side>0].up,.051f,.082f);
        }
        if(support)patch=contacts+(side>0);
        if(study){
            ArmJoints *a=&study->arm[side>0];
            a->shoulder=world(r,shoulder);a->elbow=world(r,elbow);a->wrist=world(r,wrist);
            if(sleeveContact&&!patch)study->patch[side>0]=sleevePatch(r,shoulder,elbow,wrist,k,joint);
            if(anchored){
                ContactPatch palm;
                hand(stance,toLocal(stance,a->wrist),swing,sub(wrist,elbow),k,arm,motion.effort,skin,a,contacts+(side>0),&palm);
                a->palm=palm.point;
                if(floor)study->patch[side>0]=palm;
            }else if(support)hand(stance,toLocal(stance,a->wrist),swing,sub(wrist,elbow),k,arm,motion.effort,skin,a,patch,study->patch+(side>0));
            else hand(r,wrist,swing,sub(wrist,elbow),k,arm,motion.effort,skin,a,patch,study->patch+(side>0));
            continue;
        }
        if(!drop&&!shared&&!r->detail)dressArm(r,shoulder,elbow,wrist,k,joint,coat,trim);
        if(anchored)hand(stance,toLocal(stance,world(r,wrist)),swing,sub(wrist,elbow),k,arm,motion.effort,skin,NULL,contacts+(side>0),NULL);
        else if(!patch&&liftingHand(&r->load,side))
            loadHand(stance,side,toLocal(stance,world(r,wrist)),toLocal(stance,world(r,elbow)),0,skin);
        else if(support){
            Vec palm=world(r,wrist);
            if(side==motion.load.protect.side){
                Vec axis=vec(-stance->sn,stance->cs,0);
                supportShadow(add(palm,add(mul(axis,.07f),vec(0,0,-.017f))),axis,.037f,.068f);
            }
            hand(stance,toLocal(stance,palm),swing,sub(wrist,elbow),k,arm,motion.effort,skin,NULL,patch,NULL);
        }
        else hand(r,wrist,swing,sub(wrist,elbow),k,arm,motion.effort,skin,NULL,patch,NULL);
    }
    r->tissue=NULL;
    r->outfit=NULL;
    release(outfit);
    release(scratch);
    r->origin=world(r,vec(0,.032f,1.553f+.003f*breath+.0016f*r->expression.inhalation));
    if(trunkRoll)r->nodCos=0;
    r->lean=0;
    float gaze=(study?0:pose.angle*DEG)+twist*.27f+restTurn+turnTo+motion.neckYaw;
    r->cs=cosine(gaze);r->sn=sine(gaze);
    if(drop){
        r->basis=&drop->head;r->cs=stance->cs;r->sn=stance->sn;r->nodCos=0;
        Vec neck=sub(drop->pos[D_HEAD],mul(drop->head.up,.113f*height));
        r->origin=world(stance,floorLocal(neck,height));
    }
    if(!drop&&(r->makeup||r->load.kind||motion.driven)&&(r->expression.pitch||r->expression.roll||motion.bank||motion.headPitch)){
        r->pivot=vec(0,-.024f,.048f);
        r->nodSin=sine(r->expression.pitch+motion.headPitch);r->nodCos=cosine(r->expression.pitch+motion.headPitch);
        r->tiltSin=sine(r->expression.roll+motion.bank);r->tiltCos=cosine(r->expression.roll+motion.bank);
    }
    if(study){
        study->head=*r;
        study->head.scale.x=shape->face?ratio(shape->face):(longHair?.97f:1.012f);
        study->head.scale.y=shape->face?1:(longHair?.96f:1);
        if(drop)study->head.origin=sub(study->head.origin,mul(drop->head.up,1.553f*height));
        else study->head.origin.z-=1.553f*height;
        study->head.pivot.z+=1.553f;
        return;
    }
    r->scale.x*=shape->face?ratio(shape->face):(longHair?.97f:1.012f);
    r->scale.y*=shape->face?1:(longHair?.96f:1);
    U32 identity=r->makeup?(U32)r->makeup->frontId:(U32)o->id;
    float opening=blinkAperture(time,identity,longHair)*(1-r->expression.lidDrop);
    if(r->preview){
        if(r->preview->aim||r->preview->x||r->preview->z){
            r->expression.focusMeters=0;
            r->expression.gazeX=clamp(r->preview->x,-3.8f,3.8f);
            r->expression.gazeZ=clamp(r->preview->z,-2.1f,2.1f);
        }
        if(r->preview->opening>=0)opening=clamp(r->preview->opening,0,1);
    }
    if(longHair&&r->makeup){
        r->collarWidth=width;
        r->collarYaw=gaze-pose.angle*DEG-chestTurn;
        r->collarLean=motion.lean-.022f*r->greeting+r->seated*(.067f+.012f*breath+.009f*r->speech);
    }
    r->detail=r->headDetail;
    faceDetails(r,longHair,r->detail,skin,hair,opening);
}
// Keep per-arm work buffers separate from the large costume and pose
// temporaries, including on CRT-free builds with 4 KiB stack probes.
static __declspec(noinline) void articulate(Rig *r,const Object *o,Pose pose,int frame,int fps,StudyPose *study){
    ContactPatch contacts[2]={0};
    ArmPose arms[2];
    Rig stance;
    articulateBody(r,o,pose,frame,fps,study,contacts,arms,&stance);
}
void buildActor(Rig *r,const Object *o,Pose pose,int frame,int fps){
    articulate(r,o,pose,frame,fps,NULL);
}
void capturePose(Rig *r,const Object *o,Pose pose,int frame,int fps,StudyPose *study){
    Rig local=*r;
    local.scale=vec(1,1,1);
    articulate(&local,o,pose,frame,fps,study);
}
