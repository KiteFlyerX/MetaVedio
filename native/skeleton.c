#include "anatomy.h"

// Local dimensions in millimetres, with a separate origin for each
// selectable part. Only the final position is converted to metres.
enum {
    IVORY=0xeddcb7, JOINT=0xd8c69f, ENAMEL=0xfff5d9, CARTILAGE=0xaec5c5,
    FASCIA=0xeab99e, RED=0xae493d, DARK_RED=0x80342f, LIGHT_RED=0xbe5944
};
typedef struct {Vec p;float w,d;} Ring;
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
    Vertex prev[21];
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
            float angle=2*PI*i/sides,u=cosine(angle),v=sine(angle);
            Vec p=add(q.p,add(mul(wide,q.w*u),mul(thin,q.d*v)));
            Vec radial=add(mul(wide,u/q.w),mul(thin,v/q.d));
            float slope=((b.w-a.w)*u*u/q.w+(b.d-a.d)*v*v/q.d)/length;
            Vertex here=sample(r,metres(p),sub(radial,mul(axis,slope)),0,0);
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
static void belly(Rig *r,Vec a,Vec mid,Vec b,float width,float depth,U32 color){
    // Independent origin/insertion tendons and a curved belly.
    static const float profile[]={.025f,.21f,.61f,.92f,1,.90f,.62f,.23f,.025f};
    Ring path[COUNT(profile)];
    for(int i=0;i<COUNT(profile);i++){
        float t=i*.125f;
        Vec p=add(mixV(a,b,t),mul(sub(mid,mixV(a,b,.5f)),4*t*(1-t)));
        path[i]=ring(p,width*profile[i],depth*profile[i]);
    }
    sweep(r,path,COUNT(path),lateral(a,b),10,color,TRUE);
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
static Vec spinePoint(float k){
    float z=k<5?974+31*k:k<17?1129+26*(k-5):1441+21*(k-17);
    float y=-55+18*cosine(.31f*(k-2))+18*clamp((k-15)/8,0,1);
    return vec(0,y,z);
}
static void column(Rig *r){
    for(int j=0;j<24;j++){
        float k=(float)j,scale=1-.4f*k/23;
        Vec p=spinePoint(k),next=spinePoint(k+1);
        float h=(next.z-p.z)*.43f,w=24*scale;
        Ring body[]={
            ring(add(p,vec(0,0,-h)),1,1),ring(add(p,vec(0,0,-h*.91f)),w,w*.79f),
            ring(p,w*.84f,w*.70f),ring(add(p,vec(0,0,h*.91f)),w,w*.79f),
            ring(add(p,vec(0,0,h)),1,1)
        };
        sweep(r,body,COUNT(body),vec(1,0,0),10,IVORY,FALSE);
        if(j<23)bulge(r,mixV(p,next,.5f),w*.87f,w*.72f,4.3f*scale,CARTILAGE);
        for(int i=-1;i<=1;i+=2){
            Vec q=add(p,vec(i*w*.62f,-w*.85f,0));
            pin(r,add(p,vec(i*w*.57f,0,0)),q,w*.39f,w*.36f,IVORY);
            pin(r,q,add(p,vec(i*w*1.8f,-w*.89f,3)),w*.35f,w*.18f,JOINT);
        }
        pin(r,add(p,vec(0,-w*.33f,0)),add(p,vec(0,-w*2.45f,j<5?-6.f:-13.f)),
            11*scale,5*scale,IVORY);
    }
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
            Vec spine=spinePoint(16.f-j);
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
        // The clavicle bends in two directions. The scapular blade lies
        // against the posterior wall of the rib cage.
        Ring clavicle[]={
            ring(vec(13*s,86,1380),10,10),ring(vec(55*s,85,1394),8,8),
            ring(vec(103*s,58,1405),7,7),ring(vec(147*s,32,1415),9,7),
            ring(vec(171*s,10,1411),12,10)
        };
        sweep(r,clavicle,COUNT(clavicle),vec(0,0,1),9,IVORY,FALSE);
        Ring blade[]={
            ring(vec(s*85,-98,1224),2,2),ring(vec(s*94,-97,1275),29,6),
            ring(vec(s*101,-86,1330),46,8),ring(vec(s*106,-69,1370),55,11),
            ring(vec(s*94,-58,1401),27,5),ring(vec(s*83,-54,1409),1,1)
        };
        sweep(r,blade,COUNT(blade),vec(s,.49f,0),11,IVORY,FALSE);
        pin(r,vec(s*52,-103,1348),vec(s*148,-64,1388),6,10,JOINT);
        pin(r,vec(s*144,-64,1386),vec(s*171,8,1411),12,11,IVORY);
        bulge(r,vec(s*158,-22,1381),14,28,24,JOINT);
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
static void skull(Rig *r,float jaw){
    Ring cap[]={ring(vec(0,-21,1594),37,43),ring(vec(0,-27,1615),55,61),
        ring(vec(0,-32,1650),66,75),ring(vec(0,-32,1683),70,82),
        ring(vec(0,-20,1703),72,92),ring(vec(0,-17,1744),74,88),
        ring(vec(0,-21,1774),60,70),ring(vec(0,-24,1788),36,44),ring(vec(0,-27,1793),1,1)};
    sweep(r,cap,COUNT(cap),vec(1,0,0),20,IVORY,FALSE);
    bulge(r,vec(0,58,1625),34,22,22,IVORY);
    for(int k=-1;k<=1;k+=2){
        float s=(float)k;
        Ring orbit[19];
        for(int j=0;j<=18;j++){
            float a=2*PI*j/18;
            orbit[j]=ring(vec(s*(31+25*cosine(a)),65-12*cosine(a),1670+21*sine(a)),6,6);
        }
        sweep(r,orbit,19,vec(0,1,0),8,IVORY,FALSE);
        bulge(r,vec(s*45,48,1646),17,19,15,IVORY);
        pin(r,vec(60*s,-8,1655),vec(54*s,48,1646),9,10,JOINT);
        pin(r,vec(s*5,75,1686),vec(s*10,87,1652),6,5,IVORY);
        pin(r,vec(s*11,86,1652),vec(s*18,72,1630),4,8,IVORY);
        Ring mandible[]={ring(vec(s*54,4,1640),10,11),ring(vec(s*51,3,1605),8,17),
            ring(vec(s*46,6,1582-8*jaw),11,17),ring(vec(s*29,53-5*jaw,1579-13*jaw),10,13),
            ring(vec(0,70-6*jaw,1577-15*jaw),11,15)};
        sweep(r,mandible,5,vec(1,0,0),10,IVORY,FALSE);
        for(int j=0;j<7;j++){
            float a=(j+.5f)*.2f;
            float x=s*30*sine(a),y=45+34*cosine(a);
            bulge(r,vec(x,y,1605),4.2f,5,7,ENAMEL);
            bulge(r,vec(x*.94f,y-3-6*jaw,1593-15*jaw),4,5,7,ENAMEL);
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
static void limbs(Rig *r,float s,BOOL legs){
    if(legs){
        bulge(r,vec(82*s,0,916),24,25,25,IVORY);
        pin(r,vec(82*s,0,916),vec(s*122,0,883),16,20,IVORY);
        shaft(r,vec(125*s,-4,905),vec(91*s,6,512),23,14,32,12);
        bulge(r,vec(95*s,37,534),18,11,23,JOINT);
        shaft(r,vec(91*s,6,515),vec(107*s,0,65),32,13,21,10);
        shaft(r,vec(123*s,2,492),vec(138*s,-6,49),10,7,12,-4);
        bulge(r,vec(s*110,-21,38),29,40,25,IVORY);
        bulge(r,vec(s*110,20,47),34,48,25,IVORY);
        digits(r,s,TRUE);
    }else{
        bulge(r,vec(s*175,0,1390),25,24,24,IVORY);
        shaft(r,vec(s*175,0,1390),vec(s*238,0,1086),22,11,24,-5);
        shaft(r,vec(s*231,-9,1098),vec(s*282,-14,812),16,7,10,-4);
        shaft(r,vec(s*246,10,1085),vec(s*297,14,810),10,8,15,4);
        bulge(r,vec(s*291,3,808),20,27,11,JOINT);
        digits(r,s,FALSE);
    }
}
// Endpoints follow the same bony landmarks as the articulated layers.
static void muscles(Rig *r,float s,int group,const Anatomy *body){
    float b=body->breath;
    if(group==NECK_MUSCLE){
        belly(r,vec(53*s,-8,1620),vec(34*s,31,1512),vec(12*s,81,1388),15,12,RED);
        belly(r,vec(23*s,44,1576),vec(14*s,48+5*body->swallow,1499),vec(7*s,71,1396),10,8,LIGHT_RED);
        belly(r,vec(22*s,-62,1613),vec(55*s,-64,1474),vec(157*s,-26,1401),37,20,DARK_RED);
    }else if(group==CHEST_MUSCLE){
        for(int j=0;j<4;j++){
            float h=1366.f-32*j;
            belly(r,vec(4*s,96+7*b,h),vec(79*s,98+6*b-j*4,h+10*j),vec(173*s,31,1356.f-j*9),25,23,j%2?RED:LIGHT_RED);
        }
        belly(r,vec(s*63,-87,1404),vec(s*91,-105,1274),vec(s*33,-82,1040),75,22,DARK_RED);
        belly(r,vec(s*146,26,1234),vec(s*116,46,1126),vec(s*91,30,977),34,45,RED);
        for(int j=0;j<4;j++){
            float h=1217.f-67*j;
            belly(r,vec(33*s,90,h+18),vec(33*s,94+4*b,h-18),vec(29*s,84,h-55),30,18,j%2?RED:LIGHT_RED);
        }
        for(int j=0;j<5;j++){
            float h=1331.f-j*29;
            belly(r,vec(111*s,67,h),vec(139*s,37,h-24),vec(144*s,-15,h-61),14,15,LIGHT_RED);
        }
    }else if(group==ARM_MUSCLE){
        belly(r,vec(141*s,5,1415),vec(187*s,4,1369),vec(205*s,0,1245),47,55,RED);
        belly(r,vec(170*s,27,1371),vec(204*s,32,1214),vec(241*s,20,1073),37,28,LIGHT_RED);
        belly(r,vec(168*s,-31,1379),vec(206*s,-33,1220),vec(238*s,-21,1084),39,27,DARK_RED);
        belly(r,vec(215*s,16,1208),vec(234*s,7,1134),vec(239*s,12,1070),29,21,RED);
        belly(r,vec(245*s,-2,1146),vec(267*s,19,1022),vec(295*s,16,842),29,23,RED);
        belly(r,vec(218*s,2,1096),vec(239*s,22,1002),vec(279*s,4,812),22,23,LIGHT_RED);
        belly(r,vec(252*s,-9,1090),vec(261*s,-24,991),vec(293*s,-13,810),32,22,DARK_RED);
    }else{
        belly(r,vec(56*s,-68,1002),vec(82*s,-75,916),vec(130*s,-16,803),76,49,RED);
        belly(r,vec(113*s,25,980),vec(105*s,63,740),vec(96*s,34,531),43,33,LIGHT_RED);
        belly(r,vec(138*s,3,916),vec(147*s,14,716),vec(104*s,34,511),39,55,RED);
        belly(r,vec(68*s,9,880),vec(58*s,34,675),vec(82*s,33,505),36,41,RED);
        belly(r,vec(49*s,-21,868),vec(70*s,-49,719),vec(84*s,-14,497),47,38,DARK_RED);
        belly(r,vec(109*s,-25,900),vec(128*s,-46,720),vec(122*s,-15,504),34,37,RED);
        belly(r,vec(124*s,34,964),vec(79*s,80,751),vec(66*s,14,498),14,11,0xba624b);
        belly(r,vec(72*s,-16,530),vec(88*s,-43,369),vec(106*s,-40,109),33,36,RED);
        belly(r,vec(120*s,-15,501),vec(127*s,-37,355),vec(111*s,-40,109),27,34,LIGHT_RED);
        belly(r,vec(111*s,24,495),vec(115*s,32,340),vec(96*s,26,62),29,21,LIGHT_RED);
        belly(r,vec(126*s,4,492),vec(141*s,-2,328),vec(136*s,-10,79),19,26,DARK_RED);
        pin(r,vec(s*110,-45,179),vec(s*110,-48,35),11,9,FASCIA);
    }
}
void skeleton(Rig *rig,const Anatomy *body){
    Rig part;
    for(int id=SKULL;id<=LEG_MUSCLE;id++){
        if(!organRig(&part,rig,body,id))continue;
        switch(id){
            case SKULL:skull(&part,body->jaw);break;
            case SPINE:column(&part);break;
            case RIBS:cage(&part,body);break;
            case PELVIS:basin(&part);break;
            case ARM_BONES:case LEG_BONES:
                limbs(&part,-1,id==LEG_BONES);limbs(&part,1,id==LEG_BONES);break;
            default:
                muscles(&part,-1,id,body);muscles(&part,1,id,body);break;
        }
    }
}
