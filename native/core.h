#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <xmmintrin.h>

typedef unsigned int U32;
typedef unsigned char U8;
typedef unsigned long long U64;
typedef struct { float x,y,z; } Vec;
#define COUNT(a) ((int)(sizeof(a)/sizeof((a)[0])))
#define RENDER_VERSION 0x20270203u
#define PI 3.14159265f
#define DEG (PI/180.f)
static inline int minI(int a,int b){return a<b?a:b;}
static inline int maxI(int a,int b){return a>b?a:b;}
static inline int limit(int v,int lo,int hi){return minI(hi,maxI(lo,v));}
static inline float clamp(float v,float lo,float hi){return v<lo?lo:v>hi?hi:v;}
static inline float root(float v){return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(v)));}
static inline Vec vec(float x,float y,float z){Vec v={x,y,z};return v;}
static inline Vec add(Vec a,Vec b){return vec(a.x+b.x,a.y+b.y,a.z+b.z);}
static inline Vec sub(Vec a,Vec b){return vec(a.x-b.x,a.y-b.y,a.z-b.z);}
static inline Vec mul(Vec a,float s){return vec(a.x*s,a.y*s,a.z*s);}
static inline float dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static inline Vec cross(Vec a,Vec b){return vec(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);}
static inline Vec unit(Vec a){float d=root(dot(a,a));return d<1e-7f?vec(0,0,1):mul(a,1.f/d);}
static inline Vec mixV(Vec a,Vec b,float t){return add(a,mul(sub(b,a),t));}
float sine(float rad);
static inline float cosine(float rad){return sine(rad+PI*.5f);}
Vec turn(Vec a,float yaw);
// In the portrait sampler each bilinear read performs three mixes.
// Keep constant and already bounded weights visible to the optimizer.
static inline U32 mixColor(U32 a,U32 b,int t){
    U32 u=(U32)limit(t,0,256);
    U32 rb=((a&0xff00ff)*(256-u)+(b&0xff00ff)*u)>>8;
    U32 g=((a&0xff00)*(256-u)+(b&0xff00)*u)>>8;
    return (rb&0xff00ff)|(g&0xff00);
}
U32 digest(const void *ptr,U32 n);
void *allocate(SIZE_T size);
void release(void *p);
U64 ticks(void);
void logLine(const WCHAR *s);
BOOL argument(const WCHAR *arg);
int tests(void);
int studio(void);
BOOL drawTest(const WCHAR *path);

enum { BOX, GROUND, COLUMN, ACTOR, STREET, CHAIR, WORKBENCH, CARGO, TYPES };
enum { FREE, LOOK, CHASE, OFFSET };
enum { OBJECTS=96, KEYS=32, MAX_FRAMES=1800, MAX_W=1920, MAX_H=1080 };
typedef struct {
    Vec position;
    float angle, pose;
} Pose;
typedef struct {int frame,hold; Pose pose;} Key;
typedef struct {
    int id,type;
    U32 color;
    Vec size;
    Pose base;
    int walk,count;
    Key keys[KEYS];
    // Previously zero alignment padding before the 64-bit source field.
    int appearance;
    U64 source;
    int revision;
    WCHAR originalAuthor[64];
    int privateOnly;
} Object;
_Static_assert(sizeof(Object)==1096,"EHP1 object layout changed");
typedef struct {
    Vec eye, offset;
    float yaw,pitch,fov,smooth;
    int mode,target;
    int count;
    Key keys[KEYS]; // position, yaw and pitch
} Camera;
enum { STAY, FACE_ACTOR, APPROACH, GREET, SIT_DOWN, STAND_UP,
       LIFT_CUP, LIFT_BOTTLE, LIFT_CRATE, HAUL, TEAM_LIFT, OFFER_LIFT, STUMBLE, UNSTEADY, OFFER_SPOT, TUMBLE,
       STEADY_SELF, WALK_TO, ACTIONS, BEATS=64 };
static inline BOOL lifting(int action){return action>=LIFT_CUP&&action<=LIFT_CRATE;}
typedef struct {
    int seat;
    float cushion;
    WCHAR notes[384];
} Continuity;
enum { VIA_POINTS=10, CAFE_TABLES=5, SEAT_BASE=-4, LAST_SEAT=SEAT_BASE-CAFE_TABLES*2+1 };
// Zero in earlier EHP5 takes and when no slippery contact was found.
typedef struct {
    int stride,lower;
    float friction[2],plant[2],onset,speed,walk;
    int knees; // bit i is set when the corrective foothold also gives way
} Crossing;
// A shared take occupies one ordinary route record. All contact samples
// are reconstructed from these inputs, never stored in the project.
typedef struct {
    int peer,bench,strategy,approaches;
    Vec start,end;
    float mass,capacity[2],height[2],seconds;
    float alignment; // Small heading correction during a shared carry, in degrees.
    Vec bow; // Midpoint offset for clearing the table corners while turning.
    Crossing crossing;
} TeamLift;
typedef struct {
    float height[2],width[2];
    int assist,slick; // zero keeps the normal cloth in existing EHP5 takes
    int event,mirror; // stored in unused EHP5 route space
    int level,wallId; // 0 keeps the original take. 1..3 enable reactive steps.
    float wall;       // Signed inner face of the side wall in mark space.
    float soleGrip;   // First landing, zero preserves previously staged shots.
} Brace;
// Zero selects the geometric mass estimate or a 100% reference value.
typedef struct {U8 kg,strength,cadence,endurance;} Physique;
static inline BOOL validPhysique(Physique a){
    return (!a.kg||(a.kg>=45&&a.kg<=120))&&
        (!a.strength||(a.strength>=70&&a.strength<=130))&&
        (!a.cadence||(a.cadence>=80&&a.cadence<=110))&&
        (!a.endurance||(a.endurance>=70&&a.endurance<=130));
}
static inline float relativeLevel(U8 value){return value?.01f*value:1;}
static inline float bodyMass(Physique a,float w,float h){return a.kg?(float)a.kg:72*w*w*h;}
// Stored in previously unused route space. Zero replays the original
// landing and end mark so existing blocking and follow-up actions survive.
typedef struct { int direction,level,rise; Physique physique; int routed; } DropCue;
// Contact goals in millimetres relative to the initial mark. Recording
// the floor measurements makes arbitrary seeks independent of the editor.
enum { WALK_STEPS=48, WET_SHOE=128 };
typedef struct {short x,y,z;signed char heading;U8 surface;} Landing;
typedef struct {unsigned short tick; U8 direction,level;} WalkPush;
typedef struct {
    Landing goal[WALK_STEPS];
    U8 count,lead,height,build,appearance,initialWet,fps,interrupted;
    U8 pause[WALK_STEPS]; // added double support before each swing, quarter seconds
    Physique physique; // immutable for this take, even when the role is edited later
    unsigned short initialLoss[2]; // remaining fatigue in ten-thousandths
    WalkPush pushes[4];
} WalkPlan;
_Static_assert(sizeof(WalkPlan)==464,"EHP7 contact record");
typedef struct {
    int peer,assist,wet;
    Vec offset;
    float width,height,release;
} Footing;
typedef struct {
    int count;
    // A haul uses at most eight waypoints. Keep the last two slots for
    // the support IDs and physical parameters of this recorded take.
    union {
        Vec via[VIA_POINTS];
        TeamLift team;
        Brace brace;
        WalkPlan walk;
        DropCue drop;
        struct {
            // A slippery crossing is straight. Its unused waypoint space
            // records the spotter and grip, keeping the EHP5 record size.
            union { Vec path[VIA_POINTS-2]; Footing skid; };
            int pickup,drop;
            float mass,capacity,height,seconds;
        } carry;
    };
    float cushion;
} Route;
_Static_assert(sizeof(Route)==472,"EHP7 route layout");
static inline float cafeY(int table){return -1.8f+3.6f*table;}
static inline Vec cafeChair(int seat){
    return vec(-2.60f,cafeY(seat/2)+(seat%2?.86f:-.86f),.093f);
}
static inline float chairYaw(int seat){return seat%2?180.f:0.f;}
typedef struct {
    WCHAR name[24],identity[96],goal[96],memory[128];
} Role;
typedef struct {
    int actor,target,action,first,last;
    Pose from,to;
    WCHAR line[65],memory[128];
} Beat;
typedef struct {
    Role roles[OBJECTS];
    WCHAR direction[192];
    int count;
    Beat beats[BEATS];
} Drama;
// Stable on-disk profile, co-indexed with the owning object. Connection
// numbers are references only. No URLs, access tokens or pointers here.
enum { CHANNELS=12, PHOTO_SIDE=256, PHOTO_PIXELS=PHOTO_SIDE*PHOTO_SIDE };
enum { LOCK_PERSONA=1, LOCK_STYLE=2, LOCK_SHAPE=4, LOCK_COLORS=8 };
typedef struct {
    int height,build,face,jaw,eyes,nose;  // cm, then percentages. Zero = legacy.
    U32 skin,hair,pants;
} Shape;
typedef struct {
    WCHAR publicFacts[192],privateFacts[192],persona[160],style[192];
    int acting,design,image,locks;
    Shape shape;
    Physique physique; // EHP1-6 alignment gap, cleared on import
    U64 photo;
} Profile;
_Static_assert(sizeof(Profile)==1536&&FIELD_OFFSET(Profile,photo)==1528,"Profile photo offset");
typedef struct {
    int next;
    WCHAR goal[96],mood[40];
} Reaction;
enum { FRONT_REF, OBLIQUE_REF, SIDE_REF, VIEW_TOTAL, GUIDE_MAX=16 };
// Landmark positions refer to the square preview, in [0,255]. The PNG
// originals remain immutable. Scaling a window does not alter the data.
typedef struct { int x,y; } Mark;
typedef struct {
    int enabled,mirror;
    Mark point[GUIDE_MAX];
} Guides;
// Dimensions in local head millimetres, before global actor scale.
// A zero measurement means use the procedural default.
typedef struct {
    int eyeZ,lid,brow,noseZ,wing,lipZ,mouth,lip,chinOffset,cheekOffset;
} Features;
typedef struct {
    U64 oblique,side;
    Guides guides[VIEW_TOTAL];
    Features features;
} FaceSet;
// Derived per draw from the immutable analysis image. Never part of an
// EHP record. The silhouette is measured in preview pixels at 1 row/pixel.
typedef struct {
    int rows;
    float edge[116],observed[116],tip,seam;
} ProfileTrace;
typedef struct {
    int fps,frames,cut,night,fog,season;
    float lightAngle;
    int count,nextId;
    Object obj[OBJECTS];
    Camera cam[2];
    Drama drama;
    U32 reserved; // Former EHP2 tail padding.
    Route routes[BEATS]; // Separate tail so EHP1 and EHP2 remain readable.
    Continuity prior[OBJECTS];
    Profile profiles[OBJECTS];
    Reaction reactions[BEATS];
    WCHAR world[384];
    FaceSet faces[OBJECTS];
} Project;
#define FOURTH_PROJECT_BYTES 450840
#define FIFTH_PROJECT_BYTES 495384
#define SIXTH_PROJECT_BYTES 515864
#define ROUTE_GROWTH ((472-128)*BEATS)
_Static_assert(sizeof(Project)==FIFTH_PROJECT_BYTES+ROUTE_GROWTH,"EHP7 project layout");
_Static_assert(FIELD_OFFSET(Project,faces)==FOURTH_PROJECT_BYTES+ROUTE_GROWTH,"EHP4 suffix layout");
U64 referenceId(const Project *p,int index,int view);
BOOL validFaceSet(const Project *p,int index);
#define THIRD_PROJECT_BYTES 284952
_Static_assert(FIELD_OFFSET(Project,profiles)==THIRD_PROJECT_BYTES+ROUTE_GROWTH,"EHP3 suffix layout");
BOOL validShape(const Shape *shape);
int actingChannel(const Project *p,int index);
const WCHAR *currentGoal(const Project *p,int index,int frame);
U64 keepPhoto(const U32 *pixels,const U8 *png,int bytes);
const U8 *getOriginal(U64 id,int *bytes);
const U32 *getPhoto(U64 id);
void clearPhotoCache(void);
void clearTextureCache(void);
#define SECOND_PROJECT_BYTES 202264
_Static_assert(FIELD_OFFSET(Project,routes)==SECOND_PROJECT_BYTES,"EHP2 project layout");
float sittingAt(const Project *p,int actor,int frame,float *cushion);
int seatAt(const Project *p,int actor,int frame);
int seatOwner(const Project *p,int seat,int frame);
const WCHAR *actionLabel(int action);
#define LEGACY_PROJECT_BYTES 107152
_Static_assert(FIELD_OFFSET(Project,drama)==LEGACY_PROJECT_BYTES,"Legacy project layout");
Pose stagePose(const Project *p,const Object *o,int frame,Object *body);
const Beat *speakingAt(const Project *p,int frame);
BOOL validDrama(const Project *p);
void clearBeats(Project *p);
BOOL continueShot(const Project *src,Project *dest);
BOOL usedSeat(const Project *p,const Object *o);
typedef struct {Vec eye,aim; float fov; int missing;} View;
extern const WCHAR *const typeName[TYPES];
int findObject(const Project *p,int id);
int insertObject(Project *p,int type,Vec at);
void copyLook(Project *dest,int to,const Project *src,int from);
void removeObject(Project *p,int index);
void setup(Project *p,int sample);
BOOL validProject(const Project *p);
BOOL validObject(const Object *o);
Pose evaluate(const Pose *base,const Key *keys,int count,int frame);
Pose atFrame(const Object *o,int frame);
int setKey(Key *keys,int *count,int frame,Pose pose,int hold);
int delKey(Key *keys,int *count,int frame);
View cameraAt(const Project *p,int frame,int which);
void changeDuration(Project *p,int frameCount);

typedef struct {
    int w,h,triangles,missing;
    U32 *pixels;
    float *depth;
    int *ids;
    int current;
    Vec eye,right,up,forward,light;
    float focal;
    U32 haze;
    int fog,night;
    float *diffuse,*bounce;
    Vec sunRight,sunUp,skyline;
    int street;
    Vec quayOrigin,quayX,quayY,quayScale;
    float time;
    const struct Makeup *makeup;
    // Axis for comparing a single-actor side view against the photo.
    Vec profileRoot,profileBase;
    int fitRows[VIEW_TOTAL],fitYaw,matched[2];
    U32 skullId;
    BOOL clay,study,skinDetail;
} Surface;
typedef struct {Vec p;float u,v,light,bounce,sheen;} Vertex;
void initSurface(Surface *s);
void drawDialogue(Surface *s,const Project *p,int frame);
void startFrame(Surface *s,int w,int h,View cam,int night,int fog);
void triangle(Surface *s,Vertex a,Vertex b,Vertex c,U32 color,int texture);
void render(Surface *s,const Project *p,int frame,int which,int w,int h);
void renderUncorrected(Surface *s,const Project *p,int frame,int w,int h);
typedef struct {float x,z,opening;BOOL clay,aim,clean;} EyePreview;
void renderPortrait(Surface *s,const Project *p,int frame,int side,const EyePreview *eyes);

BOOL writeAll(HANDLE h,const void *data,U32 bytes);
BOOL readAll(HANDLE h,void *data,U32 bytes);
BOOL finishFile(HANDLE h,const WCHAR *temp,const WCHAR *dest,BOOL replace);
enum { SHOTS=12 };
typedef struct {int count,current; int episode[SHOTS];Project shots[SHOTS];} Book;
BOOL saveBook(const WCHAR *path,const Book *book);
BOOL loadBook(const WCHAR *path,Book *book);
BOOL saveProject(const WCHAR *path,const Project *p);
BOOL loadProject(const WCHAR *path,Project *p);
BOOL bitmap(const WCHAR *path,int w,int h,const U32 *pixels);
typedef struct {U64 id,parent;int version,parentVersion;WCHAR author[64],tags[48],note[96]; Object object;} Asset;
BOOL publish(const WCHAR *path,const Object *obj,BOOL forked);
BOOL readAsset(const WCHAR *path,Asset *a);
BOOL publishVersion(const WCHAR *path,Object *obj,BOOL forked,const WCHAR *tags,const WCHAR *note,int privateOnly);
BOOL importAsset(const WCHAR *path,Project *p);
BOOL pick(HWND owner,WCHAR *path,int format,BOOL save);
enum { PROJECT_FILE,ASSET_FILE,STILL_FILE,VIDEO_FILE,CAMERA_FILE,MOTION_FILE,LIGHT_FILE,PNG_FILE };
BOOL motionPreset(const WCHAR *path,Object *o,BOOL save);
BOOL lightingPreset(const WCHAR *path,Project *p,BOOL save);
BOOL shareBook(const WCHAR *path,const Book *book);
BOOL saveCamera(const WCHAR *path,const Camera *cam);
BOOL loadCamera(const WCHAR *path,Camera *cam);
BOOL privateFolder(WCHAR *path);
int jpegEncode(const U32 *pixels,int width,int height,U8 *buffer,int capacity);
BOOL jpegCheck(const U8 *data,int size,int width,int height);
typedef struct {
    HANDLE file,log;
    int next,frames,w,h,fps;
    U32 offset,check;
    WCHAR path[MAX_PATH],part[MAX_PATH],journal[MAX_PATH];
    U32 sizes[MAX_FRAMES];
    U8 *data;
} Movie;
BOOL openSegment(Movie *m,const WCHAR *path,const Project *p,int w,int h,int first,int count);
BOOL openMovie(Movie *m,const WCHAR *dest,const Project *p,int w,int h);
BOOL appendMovie(Movie *m,const U32 *pixels);
BOOL finishMovie(Movie *m);
void pauseMovie(Movie *m);
BOOL checkMovie(const WCHAR *path,int w,int h,int fps,int frames);
