#pragma once
#include "core.h"
#include "load.h"
#include "expression.h"
#include "reconstruct.h"
#include "brace.h"
#include "contact.h"
#include "tumble.h"

// World coordinates are metres, Z up. Only the street mesh is retained between frames.
enum { PLASTER, STONE, TILE, FOLIAGE, WOOD, GLASS, LEATHER, CLOTH, PAVER, BARK, PORE, HAIR_FIBER, RIB, EYE, FACE_MAP, EAR_MAP, HAIR_MAP, LOCK_MAP, NECK_MAP, CORNEA_MAP, ROOT_MAP, JUNCTION_MAP, SOLID=-1, LASH_MAP=-2 };
enum { UNLIT=0x1000000, METAL=0x2000000, SKIN=0x4000000, LEAF=0x8000000, WATER=0x10000000, PERSON=0x20000000, INTERIOR=0x40000000 };
#define TERRACE 0x80000000u
// Outside the physical range of sample(). Negative tags distinguish
// photographed hair and skin. The skin interval [-4,-3] also carries
// the interpolated specular lobe without another full-screen buffer.
#define PHOTO_FILL (-2.f)
#define PHOTO_SKIN (-3.f)
// The pinna uses [-6,-5] for thin tissue, never for surface gloss.
#define PHOTO_EAR (-5.f)
// The interval [-2,-1.25] stores the longitudinal hair highlight.
static inline BOOL hairSample(float value){return value>=PHOTO_FILL&&value<=PHOTO_FILL+.75f;}
// Integer part stores the glint and the fractional part stores how
// much sky remains visible through subpixel fibres at the silhouette.
static inline float hairSky(float value){
    float tag=(value-PHOTO_FILL)*256;
    return 2*(tag-(int)tag);
}
// Ordinary reflected light is below 1. Oral surfaces carry the amount
// of light scattered back from the buccal walls above this threshold.
#define ORAL_FILL 2.f
static inline BOOL oralSample(float value){return value>1.f;}
typedef struct { Vertex a,b,c; U32 color; int material; } Facet;
typedef struct { Vec lo,hi; } Bounds;
typedef struct {
    Facet *faces;
    Bounds *bounds;
    int count,capacity;
} Mesh;
typedef struct {
    const U32 *pixels;
    const float *gain;
    int side,mirror;
    float u,v,scale;
    const float *surfaceGain;
    const float *veil; // Neutral studio reflection, in source channel units.
    const float *baseLight; // Local diffuse luma for registered cheek blending.
} Projection;
typedef struct {
    float x,z,radius,glintX,glintZ;
    int valid;
    Vec center,axis,right,up;
    float aimX,squeeze,lift;
    float rimY,recess,oblique;
    U32 pigment,sclera;
    float pupil;
    float upperFit[2],lowerFit[2]; // Neutral mm correction at nasal / temporal sclera.
    float refresh; // Reconstructed from the blink clock, not a persistent state.
    float padGain[5][5]; // Rows from 7 to 15 mm below the eye line.
} Iris;
// All lengths are millimetres. The skin and fat inspector read the
// same neutral chart, independent of camera tessellation or seek order.
enum { PAD_U=21, PAD_V=29, PAD_STEP=6, PAD_BASE=3, PAD_N=PAD_U*PAD_V };
typedef struct {Vec offset;float compression;} PadResponse;
typedef struct {
    PadResponse sample[PAD_N];
    int elements;
    float rowsPerMM;
} CheekField;
float skinFreedom(const Features *f,float eye,float x,float z);
void solvePad(CheekField *out,const FacialFrame *face,const Expression *e,
              const Features *f,const Vec *rest,const Vec *posed,float eye);
PadResponse samplePad(const CheekField *field,float x,float z);
BOOL cheekVolumeTest(void);
float lastFaceVolumeError(int *count,int *inverted);
typedef struct Makeup {
    Projection map[VIEW_TOTAL];
    Projection grain;
    Projection lateralGrain[2];
    float grainWeight,lightX,lightZ,halfX,halfY,halfZ;
    Vec crease[2]; // Frontalis, corrugator and outer eye compression.
    const CheekField *pads;
    const U32 *hairGuide;
    const FaceSet *source;
    U64 frontId;
    U32 skullId;
    const FaceSurface *surface;
    float gazeX,gazeZ;
    Iris iris[2];
    Vec camera,key,inverse[3];
    float aperture,opening,squint,spark;
    float lipMotion,lipWidth;
    ProfileTrace trace;
    float length,eyeSpan,eyeCenter,noseAdjust,chinAdjust;
    int cropped;
    float eye,nose,mouth,span;
    float lipV,noseV,tilt,profile,sweep;
    float skinGain[3];
    U32 skin,hair;
    Vec sternum,clavicle[2];
    float shoulderWork[2];
    struct Cervical *neck;
} Makeup;
BOOL bindMakeup(Makeup *out,const Project *p,int i,float pixels);
BOOL exposureTest(void);
BOOL skinTransportTest(void);
U32 sampleMakeup(const Makeup *face,int part,float x,float y,float z,float *diffuse,float *specular);
U32 readPortrait(const Projection *p,float u,float v);
typedef struct {Vec point,out,up,pads[5][3];} ContactPatch;
typedef struct {
    Mesh *mesh;
    Vec origin,scale,light;
    float cs,sn;
    int detail;
    Vec eye;
    BOOL person,night;
    float speech,greeting,seated,cushion;
    float lean,leanScale;
    const Shape *shape;
    const Features *features;
    int headDetail;
    float projectedHead;
    Makeup *makeup;
    Expression expression;
    const EyePreview *preview;
    Vec lockOffset[3];
    float lockTurn[3],collarWidth,collarYaw,collarLean;
    float nodSin,nodCos,tiltSin,tiltCos;
    const FacialFrame *face;
    Vec pivot;
    const Beat *action;
    const Route *route;
    const Project *timeline; // borrowed for causal pose reconstruction
    Vec lockMid[3];
    float lockMidTurn[3];
    LoadPose load;
    BraceState brace;
    int helping;
    ContactPatch sleeves[2];
    PoseCorrection correction;
    const PressureField *pressure;
    const FibreField *tissue; // borrowed only during articulation
    const struct Fabric *outfit; // shared by garment rendering and contact probes
    const DropMap *drop;
    const Axes *basis; // segment rotation before the actor's stage heading
    const struct Spine *spine;
    BOOL envelope;
    int eyeFrame,eyeActor;
} Rig;
// Body and head are built in separate local frames. Share their final
// world-space boundaries, after contact, jaw motion and skin correction.
Vertex *beginCervical(Makeup *m,int count);
void cervicalNormal(Makeup *m,int index,Vec normal,BOOL jaw);
float cervicalSpread(const Shape *shape,float width,float height);
void joinCervical(Rig *r,const Vertex *chin,int sides);
U32 shadeCervical(const Makeup *m,float lower,float upper,float t,float *light);
BOOL checkCervical(int frame,BOOL fitted);
BOOL cervicalTest(void);
BOOL hairLayerTest(void);
void cervicalLoad(Rig *r,float width,int side,Vec socket,float activation,float compression);
Vec spineSurface(const struct Spine *spine,Vec p,Vec *normal);
Features headFeatures(const Rig *r);
void prepareHead(Rig *r,int longHair,FacialFrame *frame);
void facialDynamics(Rig *r,const Project *p,int index,int frame);
void placeGlobes(Rig *head,int longHair,float opening,int sides);
void lidLashes(Rig *r,Vec start,Vec end,int upper,int index);
void fitEyes(Rig *r,float opening);
void anchorEye(Makeup *m,Vec a,Vec b);
void traceEye(const Makeup *m,Vec ray,float x,float h,float *depth,float *diffuse,U32 *color);
BOOL globeTest(void);
BOOL lockResponseTest(const Project *p,int i);
void shapeEye(const Makeup *m,Vec *point,float h);
U32 shadeEye(const Makeup *m,U32 skin,float x,float y,float z,int part);
static inline Vec headRotation(const Rig *r,Vec q){
    float y=q.y*r->nodCos-q.z*r->nodSin;
    float z=q.y*r->nodSin+q.z*r->nodCos;
    return vec(q.x*r->tiltCos+z*r->tiltSin,y,z*r->tiltCos-q.x*r->tiltSin);
}
static inline Vec world(Rig *r,Vec p){
    if(r->nodCos){
        p=add(r->pivot,headRotation(r,sub(p,r->pivot)));
    }
    if(r->lean){
        float h=p.z-.975f;
        p.z=.975f+(h-r->lean*p.y)*r->leanScale;
        p.y=(p.y+r->lean*h)*r->leanScale;
    }
    float x=p.x*r->scale.x,y=p.y*r->scale.y;
    Vec d=vec(x,y,p.z*r->scale.z);
    if(r->basis)d=rotateAxes(r->basis,d);
    return add(r->origin,vec(d.x*r->cs-d.y*r->sn,d.x*r->sn+d.y*r->cs,d.z));
}
static inline Vec normalOf(Rig *r,Vec n){
    if(r->lean)n=vec(n.x,(n.y+r->lean*n.z)*r->leanScale,(n.z-r->lean*n.y)*r->leanScale);
    float x=n.x/r->scale.x,y=n.y/r->scale.y;
    Vec d=vec(x,y,n.z/r->scale.z);
    if(r->basis)d=rotateAxes(r->basis,d);
    return unit(vec(d.x*r->cs-d.y*r->sn,d.x*r->sn+d.y*r->cs,d.z));
}
static inline float sunTerm(Rig *r,Vec n){
    return dot(n,r->light)+n.z*.13f;
}
static inline Vertex sampleSurface(Rig *r,Vec p,Vec n,float u,float v,Vec *outNormal){
    if(r->spine)p=spineSurface(r->spine,p,&n);
    if(r->nodCos)n=headRotation(r,n);
    Vec norm=normalOf(r,n);
    Vec point=world(r,p);
    if(r->pressure)compressSurface(r->pressure,&point,&norm);
    if(r->envelope)deformDrop(r->drop,&point,&norm);
    if(outNormal)*outNormal=norm;
    Vertex out={point,u,v,sunTerm(r,norm),0};
    if(r->person){
        Vec view=unit(sub(r->eye,out.p));
        float facing=clamp(dot(view,norm),0,1);
        float fill=dot(norm,vec(-.47f,-.34f,.75f));
        float rim=1-facing;
        out.bounce=.22f*fill+.095f*facing+.21f*rim*rim*rim;
    }
    return out;
}
static inline Vertex sample(Rig *r,Vec p,Vec n,float u,float v){
    return sampleSurface(r,p,n,u,v,NULL);
}
static inline float random01(U32 *seed){
    *seed=1664525u*(*seed)+1013904223u;
    return (float)(*seed>>8)*(1.f/16777216.f);
}
void emit(Rig *r,Vertex a,Vertex b,Vertex c,U32 color,int mat);
void quad(Rig *r,Vec a,Vec b,Vec c,Vec d,U32 color,int mat,float u,float v);
void box(Rig *r,Vec center,Vec size,U32 color,int mat);
void rod(Rig *r,Vec a,Vec b,float ra,float rb,U32 color,int mat,int sides);
void oval(Rig *r,Vec center,Vec radii,U32 color,int mat,int sides,int rows);
void buildCafe(Rig *r,int index);
void buildChair(Rig *r,U32 wood);
void buildHarbor(Rig *r,U32 wall,int season);
void continuousBody(Rig *stance,float breath,U32 coat,U32 trim,U32 trousers,U32 skin,U32 shirt);
BOOL envelopeTests(void);
BOOL checkDenseSurface(BOOL audit);
BOOL checkContactMesh(U32 *stamp,BOOL first);
void buildActor(Rig *r,const Object *o,Pose pose,int frame,int fps);
void faceDetails(Rig *r,int longHair,int detail,U32 skin,U32 hair,float opening);
void shadowBegin(Surface *s,Vec center,BOOL changed);
void soleContact(Rig *shoe,float width);
void supportShadow(Vec position,Vec along,float radius,float span);
void groundContact(Surface *s,const Project *p,int frame);
void castShadow(Surface *s,const Mesh *mesh,int fixed);
void develop(Surface *s);
void initMaterials(void);
U32 materialColor(int material,U32 color,int x,int y);
void drawSky(Surface *s);
