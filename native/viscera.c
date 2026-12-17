#include "anatomy.h"

// Dimensions in millimetres until the final transform. +X is the
// subject's right. Solids use transverse outlines; ducts and organ
// lumens use a transported frame following their own centre line.
typedef struct {float x,y,z,w,d;} Slice;
typedef struct {float x,y,z,r;} Knot;

static float mag(float v){return v<0?-v:v;}
static float square(float v){return v*v;}
static float bell(float x,float radius){
    float t=clamp(1-square(x/radius),0,1);
    return t*t;
}
static float curve(float a,float b,float c,float d,float t){
    return b+.5f*t*((c-a)+t*((2*a-5*b+4*c-d)+t*(3*(b-c)+d-a)));
}
static Slice section(const Slice *p,int count,float t){
    t=clamp(t,0,count-1.0001f);
    int i=(int)t;
    t-=i;
    Slice a=p[maxI(i-1,0)],b=p[i],c=p[i+1],d=p[minI(i+2,count-1)];
    return (Slice){curve(a.x,b.x,c.x,d.x,t),curve(a.y,b.y,c.y,d.y,t),
        curve(a.z,b.z,c.z,d.z,t),curve(a.w,b.w,c.w,d.w,t),curve(a.d,b.d,c.d,d.d,t)};
}
static Vertex tissue(Rig *r,Vec p,Vec normal,float groove){
    Vertex v=sample(r,mul(p,.001f),normal,0,0);
    Vec view=unit(sub(r->eye,v.p)),halfway=unit(add(view,r->light));
    float shine=clamp(dot(normalOf(r,normal),halfway),0,1);
    shine=square(square(square(square(shine))));
    v.light+=.21f*shine-.53f*groove;
    v.bounce+=.12f*shine-.18f*groove;
    return v;
}
static void stitch(Rig *r,Vertex *ring,Vertex *corner,Vertex *prior,Vertex v,int i,int j,U32 color){
    if(i&&j){
        emit(r,*corner,ring[j],v,color,SOLID);
        emit(r,*corner,v,*prior,color,SOLID);
    }
    if(i)*corner=ring[j];
    *prior=ring[j]=v;
}
enum { SMOOTH, CEREBRUM, CEREBELLUM, PULMONARY, MYOCARDIUM, MUSCLE_DOME, HEPATIC, RENAL };
static Vec surfacePoint(Slice s,float a,int mode,float side,float *groove){
    float x=cosine(a),y=sine(a),z=s.z;
    float q=0;
    if(mode==CEREBRUM){
        // Flatten the medial wall of each hemisphere. Interleaving
        // sulci follow curved bands, with an oblique lateral fissure.
        float px=s.x+s.w*x,py=s.y+s.d*y;
        float band=py*.33f+.99f*sine(px*.105f+z*.149f)+.76f*sine(z*.241f-py*.082f);
        float crossBand=.31f*z+px*.075f+1.13f*sine(py*.12f+px*.07f);
        q=bell(sine(band),.5f)*.76f+bell(sine(crossBand),.44f)*.44f;
        q+=bell(z-1691+.31f*py,5)*clamp(x*side,0,1);
        q=clamp(q,0,1);
        float depth=1-.092f*q;
        x*=depth;y*=depth;
        z-=q*(s.z-1711)*.051f;
    }else if(mode==CEREBELLUM){
        q=bell(sine(z*.74f+.011f*s.y),.65f);
        x*=1-.045f*q;y*=1-.045f*q;
    }else if(mode==PULMONARY){
        float py=s.y+s.d*y;
        float base=clamp((1245-z)/91,0,1);
        z+=23*base*base*(1-.45f*mag(x)-.47f*mag(y));
        // Oblique fissures and the additional horizontal fissure in
        // the right lung. The left anterior margin curves around the heart.
        q=bell(z+.78f*py-1243,7);
        if(side>0)q+=bell(z-1272,6)*clamp((py+33)*.026f,0,1);
        if(side<0)x-=.38f*bell(z-1241,75)*clamp(y+.25f,0,1);
        x*=1-.043f*q;
        y*=1-.045f*q;
    }else if(mode==MYOCARDIUM){
        q=bell(z-1284-17*x,5)+.48f*bell(s.x+s.w*x+.42f*(1250-z)+14,5)*clamp(y,0,1);
        y*=1-.08f*q;
    }else if(mode==MUSCLE_DOME){
        z-=8*bell(s.x+s.w*x,23);
        z+=4*x;
    }else if(mode==HEPATIC){
        q=bell(s.x+s.w*x+6,8)*clamp(y,0,1);
        y*=1-.065f*q;
        z-=8*bell(s.x+s.w*x+3,14)*clamp((z-1087)/76,0,1);
    }else if(mode==RENAL){
        x+=side*.54f*bell(z-(side>0?1090:1102),25)*clamp(-x*side,0,1);
    }
    *groove=q;
    return vec(s.x+x*s.w,s.y+y*s.d,z);
}
static void solid(Rig *r,const Slice *p,int n,int mode,float side,U32 color,int columns,int steps){
    Vertex ring[49];
    int rows=(n-1)*steps;
    for(int i=0;i<=rows;i++){
        float t=(float)i/steps;
        Slice s=section(p,n,t),below=section(p,n,t-.08f),above=section(p,n,t+.08f);
        Vertex corner={0},prior={0};
        for(int j=0;j<=columns;j++){
            float a=2*PI*j/columns,q,dummy;
            Vec v=surfacePoint(s,a,mode,side,&q);
            Vec u=sub(surfacePoint(s,a+.06f,mode,side,&dummy),surfacePoint(s,a-.06f,mode,side,&dummy));
            Vec w=sub(surfacePoint(above,a,mode,side,&dummy),surfacePoint(below,a,mode,side,&dummy));
            Vec normal=i==rows?vec(0,0,1):!i?vec(0,0,-1):unit(cross(u,w));
            Vertex point=tissue(r,v,normal,q);
            stitch(r,ring,&corner,&prior,point,i,j,color);
        }
    }
}
#define FORM(P,M,S,C,A,B) solid(r,P,COUNT(P),M,S,C,A,B)

static Knot route(const Knot *p,int n,float v){
    v=clamp(v,0,n-1.0001f);
    int i=(int)v;
    float t=v-i;
    Knot a=p[maxI(0,i-1)],b=p[i],c=p[i+1],d=p[minI(i+2,n-1)];
    return (Knot){curve(a.x,b.x,c.x,d.x,t),curve(a.y,b.y,c.y,d.y,t),
        curve(a.z,b.z,c.z,d.z,t),curve(a.r,b.r,c.r,d.r,t)};
}
enum { VESSEL, LARGE_GUT, WINDPIPE, GUT };
static void tract(Rig *r,const Knot *p,int n,int style,U32 color,int sides,int steps){
    Vertex ring[25];
    Vec axis=vec(0,1,0),last=vec(p->x,p->y,p->z);
    float distance=0;
    int rows=(n-1)*steps;
    for(int i=0;i<=rows;i++){
        float t=(float)i/steps;
        Knot k=route(p,n,t),a=route(p,n,t-.025f),b=route(p,n,t+.025f);
        Vec center=vec(k.x,k.y,k.z);
        Vec tangent=unit(vec(b.x-a.x,b.y-a.y,b.z-a.z));
        float slope=dot(tangent,axis);
        if(mag(slope)>.995f)axis=mag(tangent.x)<.8f?vec(1,0,0):vec(0,0,1);
        Vec ortho=unit(cross(tangent,axis));
        axis=cross(ortho,tangent);
        Vec d=sub(center,last);
        distance+=root(dot(d,d));last=center;
        Vertex prior={0},corner={0};
        for(int j=0;j<=sides;j++){
            float v=2*PI*j/sides;
            Vec radial=add(mul(axis,cosine(v)),mul(ortho,sine(v)));
            float shape=1,shadow=0;
            if(style==LARGE_GUT){
                float band=.5f+.5f*cosine(distance*.31f+.5f*sine(3*v));
                shadow=band*band;
                shape+=.053f*cosine(3*v)-.17f*shadow;
            }else if(style==WINDPIPE){
                shadow=.5f+.5f*cosine(distance*1.09f);
                shape-=.12f*shadow;
            }else if(style==GUT){
                shadow=.21f+.18f*cosine(distance*.43f+.32f*sine(v*3));
                shape-=.1f*shadow;
            }
            Vec normal=unit(add(radial,mul(tangent,clamp((a.r-b.r)*.2f,-.9f,.9f))));
            Vec pos=add(center,mul(radial,clamp(k.r,0,60)*shape));
            stitch(r,ring,&corner,&prior,tissue(r,pos,normal,.41f*shadow),i,j,color);
        }
        if(!i||i==rows){
            Vertex cap=tissue(r,center,mul(tangent,i?1.f:-1.f),0);
            for(int j=0;j<sides;j++)emit(r,cap,ring[j],ring[j+1],color,SOLID);
        }
    }
}
#define TUBE(P,C) tract(r,P,COUNT(P),VESSEL,C,8,3)
#define DUCT(P,M,C,A,B) tract(r,P,COUNT(P),M,C,A,B)

static void brain(Rig *r){
    for(int i=-1;i<=1;i+=2){
        float k=(float)i;
        Slice hemisphere[]={
            {34*k,-23,1656,0,0},{33*k,-17,1662,23,49},{34*k,-22,1676,31,70},
            {34*k,-25,1692,33,78},{34*k,-24,1712,33,79},{33*k,-25,1737,31,72},
            {29*k,-23,1755,27,61},{23*k,-21,1769,21,40},{13*k,-24,1776,0,0}};
        FORM(hemisphere,CEREBRUM,k,0xeab6ab,48,6);
        Slice hind[]={{23*k,-65,1636,0,0},{24*k,-66,1641,19,17},
            {25*k,-66,1655,25,30},{21*k,-65,1668,19,25},{22*k,-63,1672,0,0}};
        FORM(hind,CEREBELLUM,k,0xcb9184,24,5);
    }
    static const Knot stem[]={{0,-31,1678,12},{0,-30,1650,14},{0,-36,1628,9},{0,-40,1590,7}};
    TUBE(stem,0xdeaa91);
}
static void throat(Rig *r,const Anatomy *b){
    float up=b->larynxLift;
    Knot pharynx[]={{0,21,1610-8*b->jaw,13},{0,0,1603,14},{0,-8,1582+up,13},
        {0,-6,1553+up,9},{0,-6,1507,8},{0,-8,1430,8},{0,-13,1330,9},
        {-5,-18,1250,8},{-14,-12,1160,9},{-21,4,1135,10}};
    for(int j=2;j<=5;j++)pharynx[j].r+=3*b->swallow;
    DUCT(pharynx,VESSEL,0xb8645b,12,4);
    Knot trachea[]={{0,20,1582+up,11},{0,21,1565+up,15},{0,17,1540+up,12},
        {0,15,1491,11},{0,11,1438,11},{0,6,1385,11},{0,1,1352,10}};
    DUCT(trachea,WINDPIPE,0xd6b4a0,14,15);
    for(int i=-1;i<=1;i+=2){
        float k=(float)i;
        Knot airway[]={{0,1,1352,9},{k*16,-3,1341,8},{k*39,-9,1327,7},{k*65,-17,1296,5}};
        DUCT(airway,WINDPIPE,0xc8aa91,10,9);
    }
}
static void lungs(Rig *r,const Anatomy *b){
    float inhale=b->breath;
    for(int i=-1;i<=1;i+=2){
        float k=(float)i;
        Slice lung[]={
            {78*k,-23,1153,0,0},{77*k,-18,1158,31,41},{78*k,-12,1177,48,64},
            {79*k,-12,1223,52,68},{77*k,-11,1260,53,70},{70*k,-11,1303,55,67},
            {61*k,-13,1348,49,58},{58*k,-14,1385,36,43},{55*k,-11,1404,19,22},
            {54*k,-12,1410,0,0}};
        for(int j=0;j<COUNT(lung);j++){
            Slice *s=&lung[j];
            float weight=clamp((1400-s->z)/220,0,1);
            s->z-=weight*b->diaphragmDrop;
            s->x+=k*weight*inhale*2;
            s->w*=1+.055f*inhale;
            s->d*=1+.082f*inhale;
            s->y+=2.5f*inhale;
            if(k<0&&j<6){
                s->x-=7*bell(s->z-1250,93);
                s->w*=1-.16f*bell(s->z-1250,93);
            }
        }
        FORM(lung,PULMONARY,k,k<0?0xc57874:0xd4837b,36,5);
    }
}
static void heart(Rig *r,const Anatomy *b){
    float beat=b->pulse,drop=4*b->breath;
    Slice organ[]={{-44,56,1199,0,0},{-39,53,1206,17,15},{-29,45,1225,34,28},
        {-15,36,1252,48,37},{-9,31,1270,49,40},{-7,26,1284,43,35},
        {-6,20,1298,37,32},{-7,21,1306,21,17},{-9,18,1310,0,0}};
    for(int i=0;i<COUNT(organ);i++){
        Slice *s=organ+i;
        float systole=beat*clamp((1297-s->z)/45,0,1);
        s->w*=1-.091f*systole;s->d*=1-.075f*systole;
        s->z+=5*systole-drop;s->x+=3*systole;
    }
    FORM(organ,MYOCARDIUM,0,0x9f343c,32,4);
    // Fit the coronary groove and its descending branches to the
    // contracting ventricle rather than leaving them at rest.
    for(int k=0;k<3;k++){
        Knot branch[12];
        for(int j=0;j<12;j++){
            float t=j/11.f;
            float u=k==0?5.3f-4.45f*t:k==1?4.1f+.18f*sine(5*t):3.8f-2.25f*t;
            float a=k==0?1.41f+.35f*t:k==1?.15f+2.94f*t:1.51f-1.33f*t;
            Slice s=section(organ,COUNT(organ),u);
            branch[j]=(Knot){s.x+s.w*cosine(a),s.y+s.d*sine(a),s.z,2.2f-t*1.24f};
        }
        DUCT(branch,VESSEL,k==2?0x6b3650:0xedac77,6,2);
    }
    float radius=10+beat;
    Knot pulmonary[]={{-4,43,1287-drop,radius},{-10,48,1313-drop,radius},
        {-18,29,1331,10},{-34,8,1337,8},{-58,-15,1330,6}};
    TUBE(pulmonary,0x477ca2);
}
static void diaphragm(Rig *r,const Anatomy *b){
    float shift=b->diaphragmDrop;
    Slice cap[]={{0,-6,1125,0,0},{0,-6,1129,99,49},{0,-8,1135,125,70},
        {0,-8,1145,120,69},{0,-9,1157,91,58},{0,-6,1169,60,43},{0,-5,1175,0,0}};
    for(int i=0;i<COUNT(cap);i++)cap[i].z-=shift*(.62f+.38f*i/(COUNT(cap)-1));
    FORM(cap,MUSCLE_DOME,0,0xbc6251,36,4);
}
static void liver(Rig *r,const Anatomy *b){
    Slice organ[]={{79,24,1058,0,0},{75,20,1064,28,25},{65,16,1077,48,47},
        {47,13,1094,72,61},{34,14,1114,85,63},{30,10,1135,79,62},
        {37,6,1152,57,46},{42,7,1159,0,0}};
    for(int i=0;i<COUNT(organ);i++)organ[i].z-=11*b->breath;
    FORM(organ,HEPATIC,0,0x82382f,32,4);
    Knot bile[]={{48,59,1062,2},{48,56,1072,12},{47,44,1089,10},{41,30,1104,4},
        {38,19,1092,2},{25,18,1080,2}};
    for(int i=0;i<COUNT(bile);i++)bile[i].z-=11*b->breath;
    DUCT(bile,VESSEL,0x77913f,12,4);
}
static void stomach(Rig *r,const Anatomy *b){
    float shift=8*b->breath;
    Knot sac[]={{-21,4,1135,10},{-44,14,1138,24},{-66,20,1127,36},
        {-74,22,1103,35},{-69,26,1080,32},{-56,31,1064,27},
        {-33,32,1062,20},{-9,23,1072,14},{7,20,1077,9}};
    for(int i=1;i<COUNT(sac);i++)sac[i].z-=shift;
    DUCT(sac,VESSEL,0xd38b73,24,5);
    Knot duodenum[]={{7,20,1077-shift,9},{28,11,1070-shift,10},{37,4,1053,11},
        {31,2,1037,10},{9,5,1031,10},{-23,11,1034,9}};
    DUCT(duodenum,GUT,0xc78967,12,4);
}

static void bowel(Rig *r){
    static const Knot loops[]={
        {-23,11,1034,10},{-48,18,1021,11},{-70,28,1002,11},{-56,32,985,11},
        {-28,19,993,11},{1,15,1012,11},{31,24,1015,11},{64,28,1008,11},
        {76,35,990,11},{55,34,980,11},{32,23,989,11},{16,25,976,10},
        {5,51,978,10},{-10,54,993,10},{-34,54,995,10},{-63,60,984,10},
        {-73,56,964,10},{-50,47,954,10},{-33,43,962,10},{-16,32,961,10},
        {4,23,953,10},{29,25,951,10},{50,32,950,10},{70,42,958,10},
        {75,59,975,10},{57,65,986,10},{33,65,977,10},{19,65,959,10},
        {0,61,951,10},{-23,70,943,10},{-49,66,936,10},{-44,51,922,10},
        {-18,43,926,10},{8,34,922,10},{30,36,925,10},{53,48,927,10},
        {71,54,936,10},{90,40,939,10}};
    DUCT(loops,GUT,0xda9776,12,5);
    static const Knot colon[]={
        {91,30,910,9},{96,33,926,19},{95,31,950,19},{98,24,988,18},{99,21,1025,18},
        {95,34,1044,18},{80,59,1045,17},{52,74,1032,17},{16,77,1023,17},
        {-18,76,1021,17},{-59,70,1031,16},{-88,57,1047,16},{-102,34,1053,16},
        {-107,13,1030,15},{-106,9,996,15},{-100,14,952,15},{-90,21,921,15},
        {-72,14,900,15},{-40,6,894,14},{-16,-11,906,14},{0,-32,897,14},
        {0,-36,869,14},{0,-30,835,12},{0,-22,808,8}};
    DUCT(colon,LARGE_GUT,0xbb785a,16,8);
    static const Knot appendix[]={{91,31,919,4},{85,37,900,4},{70,33,891,3},{57,23,886,2}};
    TUBE(appendix,0xa35646);
}
static void kidneys(Rig *r){
    for(int i=-1;i<=1;i+=2){
        float k=(float)i,z=1096-6*k;
        Slice kidney[]={{k*64,-40,z-51,0,0},{k*65,-40,z-45,15,12},
            {k*65,-40,z-29,24,18},{k*65,-40,z-10,26,19},
            {k*62,-40,z+12,27,19},{k*58,-40,z+31,25,18},
            {k*56,-40,z+45,17,13},{k*54,-40,z+51,0,0}};
        FORM(kidney,RENAL,k,0x954239,24,4);
        Knot ureter[]={{55*k,-27,z,5},{44*k,-28,z-9,4},{38*k,-29,1025,3},
            {38*k,-24,952,3},{30*k,-10,904,3},{17*k,14,875,3}};
        TUBE(ureter,0xdca475);
        Slice adrenal[]={{52*k,-35,z+44,0,0},{53*k,-36,z+49,17,9},
            {47*k,-35,z+58,12,8},{40*k,-32,z+68,0,0}};
        FORM(adrenal,SMOOTH,k,0xdc9b45,16,3);
    }
}
static void pancreas(Rig *r){
    static const Knot gland[]={{32,-1,1043,6},{25,-1,1057,16},{10,-3,1067,14},
        {-15,-6,1073,12},{-43,-14,1080,11},{-67,-16,1089,9},{-85,-18,1099,3}};
    DUCT(gland,GUT,0xe1a548,14,6);
    static const Slice spleen[]={{-105,-10,1066,0,0},{-105,-16,1074,13,14},
        {-101,-24,1100,19,32},{-90,-29,1133,20,30},{-81,-31,1146,0,0}};
    FORM(spleen,SMOOTH,0,0x744061,20,5);
}
static void bladder(Rig *r){
    static const Slice sac[]={{0,34,826,0,0},{0,33,835,9,9},{0,36,848,23,18},
        {0,37,865,35,25},{0,35,882,36,28},{0,35,893,27,22},{0,31,899,0,0}};
    FORM(sac,SMOOTH,0,0xd79b66,24,4);
    static const Knot outlet[]={{0,33,840,5},{0,28,823,4},{0,25,806,3}};
    TUBE(outlet,0xc79265);
}
static void vessels(Rig *r,const Anatomy *b){
    const U32 arterial=0xc53831,venous=0x365e86;
    Knot arch[]={{5,32,1282,11},{12,30,1322,12},{9,14,1349,13},
        {-8,-14,1359,13},{-19,-31,1344,12},{-21,-34,1310,11},{-18,-33,1254,11},
        {-14,-28,1194,10},{-11,-20,1122,10},{-9,-19,1060,9},{-4,-19,992,8}};
    for(int i=0;i<COUNT(arch);i++)arch[i].r*=1+.055f*b->pulse;
    DUCT(arch,VESSEL,arterial,12,4);
    static const Knot cava[]={{11,-14,992,9},{13,-14,1062,10},{14,-13,1120,11},
        {18,-8,1190,12},{20,2,1250,12},{21,10,1293,11},{22,11,1354,10},{25,7,1389,10}};
    DUCT(cava,VESSEL,venous,12,4);
    for(int i=-1;i<=1;i+=2){
        float k=(float)i,z=1096-6*k;
        Knot carotid[]={{k*8,1,1346,7},{k*18,7,1378,6},{k*22,8,1438,5},
            {k*24,8,1510,5},{k*23,0,1567,4},{k*22,-7,1620,3},{k*18,-7,1662,2}};
        Knot jugular[]={{25,7,1380,8},{k*29,9,1404,7},{k*32,7,1460,6},
            {k*32,4,1533,6},{k*30,-12,1593,5},{k*32,-17,1641,4}};
        Knot subclavian[]={{k*17,6,1378,6},{k*56,17,1398,6},{k*112,11,1390,5},{k*154,0,1368,4}};
        Knot returnArm[]={{k*31,11,1389,7},{k*70,25,1391,6},{k*119,22,1382,6},{k*158,11,1357,5}};
        Knot renalA[]={{-10,-20,z,5},{k*28,-20,z+3,4},{k*51,-32,z,4}};
        Knot renalV[]={{12,-13,z-3,6},{k*30,-15,z-4,5},{k*52,-27,z,4}};
        Knot iliacA[]={{-4,-19,992,7},{k*19,-14,965,7},{k*47,-10,941,6},{k*64,12,904,5}};
        Knot iliacV[]={{11,-14,992,8},{k*17,-6,961,7},{k*34,1,935,7},{k*55,20,898,6}};
        TUBE(carotid,arterial);TUBE(jugular,venous);TUBE(subclavian,arterial);TUBE(returnArm,venous);
        TUBE(renalA,arterial);TUBE(renalV,venous);TUBE(iliacA,arterial);TUBE(iliacV,venous);
    }
}

void viscera(Rig *rig,const Anatomy *body){
    Rig part;
    if(organRig(&part,rig,body,BRAIN))brain(&part);
    if(organRig(&part,rig,body,THROAT))throat(&part,body);
    if(organRig(&part,rig,body,LUNGS))lungs(&part,body);
    if(organRig(&part,rig,body,HEART))heart(&part,body);
    if(organRig(&part,rig,body,DIAPHRAGM))diaphragm(&part,body);
    if(organRig(&part,rig,body,LIVER))liver(&part,body);
    if(organRig(&part,rig,body,STOMACH))stomach(&part,body);
    if(organRig(&part,rig,body,BOWEL))bowel(&part);
    if(organRig(&part,rig,body,KIDNEYS))kidneys(&part);
    if(organRig(&part,rig,body,PANCREAS))pancreas(&part);
    if(organRig(&part,rig,body,BLADDER))bladder(&part);
    if(organRig(&part,rig,body,VESSELS))vessels(&part,body);
}
