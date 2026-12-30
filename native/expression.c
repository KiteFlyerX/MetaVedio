#include "mesh.h"
#include "drama.h"
#include "cargo.h"
#include "slip.h"
#include "walk.h"
#include "life.h"

static float magnitude(float v){return v<0?-v:v;}
static float ease(float t){
    t=clamp(t,0,1);
    return t*t*(3-2*t);
}
static float bell(float x,float radius){
    return ease(1-magnitude(x)/radius);
}
// Address individual events by time. No random stream or simulation needs
// to be rewound when an editor seeks to a frame or renders out of order.
static float noiseAt(U32 seed,int step){
    U32 u=seed+0x9e3779b9u*(U32)(step+1);
    u^=u>>16;u*=0x7feb352du;u^=u>>15;u*=0x846ca68bu;u^=u>>16;
    return (int)(u>>8)*(2.f/16777215.f)-1;
}
float blinkAperture(float seconds,U32 identity,int longHair){
    // Keep the first contact at the existing audition cue. Vary the
    // succeeding intervals, with a quicker close than recovery.
    float t=seconds-(longHair?1.194f:2.394f);
    int k=maxI(0,(int)(t/3.8f+.5f));
    float phase=t-3.8f*k;
    if(k)phase-=.84f*noiseAt(identity,k);
    float duration=1+.13f*noiseAt(identity^0x3475u,k);
    float gap=phase<0?(-phase-.016f)/(.098f*duration):(phase-.023f)/(.146f*duration);
    return ease(gap);
}
static float glance(U32 seed,float time){
    float a=time*(1.55f+.31f*noiseAt(seed,0));
    int k=(int)a;
    float from=noiseAt(seed,k),to=noiseAt(seed,k+1);
    return from+(to-from)*ease((a-k-.71f)*6.1f);
}
static BOOL member(WCHAR c,const WCHAR *list){
    while(*list)if(c==*list++)return TRUE;
    return FALSE;
}
static WCHAR lowerCase(WCHAR c){return c>=L'A'&&c<=L'Z'?(WCHAR)(c+32):c;}
static BOOL mentions(const WCHAR *str,const WCHAR *word){
    for(;*str;str++){
        int n=0;
        while(word[n]&&lowerCase(str[n])==word[n])n++;
        if(!word[n])return TRUE;
    }
    return FALSE;
}

// Small, bounded text cues for a silent take. Unrecognised syllables get
// a neutral vowel. Actual phoneme timing would require an audio track.
typedef struct {float open,round,spread,closure;} Mouth;
static Mouth articulation(WCHAR raw){
    WCHAR c=lowerCase(raw);
    if(!c||member(c,L" .,!?;:，、。！？；：…—\r\n\t"))return (Mouth){0};
    if(member(c,L"bmp吗没么妈吧不别办把买明怕跑忙门卖每面"))
        return (Mouth){.58f,.08f,.04f,1};
    if(member(c,L"ou我说过哦屋路去做舟出书住都送走好后有会修钥"))
        return (Mouth){.54f,.95f,0,0};
    if(member(c,L"ah啊呀大拿他她那开看下船家海还来张发亮"))
        return (Mouth){.90f,.04f,.14f,0};
    if(member(c,L"iey一你起以谢请这记定前里边见喜心"))
        return (Mouth){.39f,0,.88f,0};
    if(member(c,L"fvsz是试只时事师知匙吃直再子"))
        return (Mouth){.33f,.23f,.28f,.44f};
    return (Mouth){.64f,.10f,.16f,0};
}
// Tongue targets, blended at syllable boundaries independently of lip
// closure. The tip rises towards the alveolar ridge for a coronal sound.
static Vec lingual(WCHAR raw){
    WCHAR c=lowerCase(raw);
    if(member(c,L"tdnlsz你来那里哪天了亮能他她灯拿这走再子钥匙是试只时事师知吃直"))
        return vec(.92f,.96f,0);
    if(member(c,L"iey一以前边见喜心"))return vec(.56f,.74f,0);
    if(member(c,L"kgq开可看给个过去港"))return vec(.44f,.07f,0);
    return vec(.10f,.28f,0);
}
// The place of consonant contact is independent of the following
// vowel. Start preparing it in the previous syllable, then release
// before maximum opening. Use the same curve on both sides of a cut.
static Vec obstruction(WCHAR raw,float phase){
    float w=ease((phase+.39f)/.51f)*ease((.63f-phase)/.45f);
    if(!w)return vec(0,0,0);
    WCHAR c=lowerCase(raw);
    if(member(c,L"tdnl你来那里哪天了亮能他她灯拿大定都路"))
        return vec(w,0,0);
    if(member(c,L"sz这走再子钥匙是试只时事师知吃直"))
        return vec(.62f*w,0,0);
    if(member(c,L"kg开可看给个过港"))return vec(0,w,0);
    if(member(c,L"fv发风分非放飞方服复访"))return vec(0,0,w);
    return vec(0,0,0);
}
static void speak(Expression *e,const WCHAR *line,float t,float seconds,float gain){
    int n=lstrlenW(line);
    if(!n||t<=0||t>=1)return;
    // Group long lines to avoid strobing the jaw above a useful rate.
    int slots=minI(n,maxI(1,(int)(seconds*6)));
    float u=t*slots;
    int k=minI(slots-1,(int)u);
    float phase=u-k;
    Mouth cur=articulation(line[k*n/slots]);
    Mouth prev=k?articulation(line[(k-1)*n/slots]):(Mouth){0};
    Mouth next=k+1<slots?articulation(line[(k+1)*n/slots]):(Mouth){0};
    // Anticipate the next vowel with the lips. Briefly close for a
    // bilabial, then lower the jaw. Pauses retain a closed centre.
    // A single cubic crosses each syllable boundary. Two separate
    // half-curves would stop and restart the lips at every boundary.
    float before=ease(.5f-phase/.91f),after=ease(.5f+(phase-1)/.91f);
    float now=1-before-after;
    float beat=sine(PI*phase);
    float accent=.69f+.31f*beat*beat;
    float contact=cur.closure*ease((.47f-phase)/.405f)+next.closure*ease((phase-.56f)/.42f);
    // Measure phrase attack and release in seconds. A short response
    // still needs time to open and a long one must not fade for seconds.
    float envelope=ease(t*seconds/.126f)*ease((1-t)*seconds/.173f);
    Vec cue=obstruction(line[k*n/slots],phase);
    if(k+1<slots)cue=add(cue,obstruction(line[(k+1)*n/slots],phase-1));
    cue=mul(cue,envelope*(1-contact));
    e->tipSeal=cue.x;
    e->dorsalSeal=cue.y;
    e->dentalCurl=cue.z;
    // The jaw stays closer to the upper incisors through a consonant.
    // Preserve the measured actor-specific hinge for the whole stroke.
    e->jaw=clamp((prev.open*before+cur.open*now+next.open*after)*accent*
        (1-contact)*gain*envelope*(1-.27f*cue.x-.15f*cue.y-.38f*cue.z),0,1);
    e->spread=(prev.spread*before+cur.spread*now+next.spread*after)*envelope;
    e->round=(prev.round*before+cur.round*now+next.round*after)*envelope;
    e->press=clamp(contact,0,1)*envelope;
    Vec tongue=lingual(line[k*n/slots]);
    if(k+1<slots)tongue=mixV(tongue,lingual(line[(k+1)*n/slots]),ease((phase-.42f)/.58f));
    e->tongueUp=tongue.x*envelope*(1-.72f*contact)*(1-.52f*e->jaw);
    e->tongueFront=tongue.y*envelope*(1-.31f*cue.y);
}

// Weights are intentionally independent of the measured rest shape.
// An explicit mood overrides punctuation. Listeners react to public
// dialogue only, never to the speaker's private state.
typedef struct {float smile,brow,inner,squint,asymmetry;} Affect;
static Affect emotion(const WCHAR *mood,const Beat *b){
    if(mentions(mood,L"怒")||mentions(mood,L"生气")||mentions(mood,L"气愤")||mentions(mood,L"angry"))
        return (Affect){-.55f,-.26f,-.93f,.59f,.12f};
    if(mentions(mood,L"悲")||mentions(mood,L"难过")||mentions(mood,L"失落")||
       mentions(mood,L"伤心")||mentions(mood,L"不开心")||mentions(mood,L"不高兴")||
       mentions(mood,L"sad")||mentions(mood,L"unhappy"))
        return (Affect){-.94f,-.12f,.87f,.27f,.08f};
    if(mentions(mood,L"惊")||mentions(mood,L"诧异")||mentions(mood,L"surpris"))
        return (Affect){.06f,.96f,.28f,-.86f,.14f};
    if(mentions(mood,L"高兴")||mentions(mood,L"喜")||mentions(mood,L"开心")||
       mentions(mood,L"愉快")||mentions(mood,L"笑")||mentions(mood,L"happy"))
        return (Affect){1,.24f,.05f,.60f,.13f};
    if(mentions(mood,L"释然")||mentions(mood,L"轻松")||mentions(mood,L"欣慰")||mentions(mood,L"reliev"))
        return (Affect){.68f,.12f,.1f,.32f,.1f};
    if(mentions(mood,L"紧张")||mentions(mood,L"害怕")||mentions(mood,L"担心")||
       mentions(mood,L"不安")||mentions(mood,L"nervous"))
        return (Affect){-.33f,.18f,.71f,-.27f,.06f};
    if(mentions(mood,L"疑")||mentions(mood,L"试探")||mentions(mood,L"犹豫")||
       mentions(mood,L"curious")||mentions(mood,L"confus"))
        return (Affect){-.14f,.21f,-.44f,.19f,.73f};
    if(mentions(b->line,L"？")||mentions(b->line,L"?"))
        return (Affect){.08f,.34f,.22f,-.16f,.32f};
    if(mentions(b->line,L"！")||mentions(b->line,L"!"))
        return (Affect){.08f,.45f,.21f,-.18f,.14f};
    if(b->action==GREET)return (Affect){.52f,.28f,0,.13f,.13f};
    return (Affect){0};
}
static Vec eyeLevel(const Project *p,int i,int frame,Pose pose){
    const Object *o=&p->obj[i];
    float height=p->profiles[i].shape.height*.01f;
    if(!height)height=o->appearance?1.71f:1.8f;
    float cushion=0;
    float seated=sittingAt(p,o->id,frame,&cushion);
    pose.position.z+=o->size.z*(height*.93f-seated*(height*.48f-cushion));
    return pose.position;
}
// Track the previous and present speaker through the change of turn.
// Interpolate inverse distance so the eyes converge continuously from
// infinity, and let the neck catch up after the initial saccade.
static void attend(Expression *e,const Project *p,int i,int frame,Pose pose,
    int partner,float eyes,float neck,BOOL listener){
    int j=findObject(p,partner);
    if(j<0||j==i||p->obj[j].type!=ACTOR||(eyes<=0&&neck<=0))return;
    Vec own=eyeLevel(p,i,frame,pose);
    Vec other=eyeLevel(p,j,frame,stagePose(p,p->obj+j,frame,NULL));
    Vec local=turn(sub(other,own),-pose.angle);
    float d=root(dot(local,local));
    if(d<.15f||d>9||local.y<=0||!canObserve(p,frame,own,other))return;
    float weight=ease((9-d)*.5f)*ease(local.y/d*3);
    eyes*=weight;neck*=weight;
    if(listener){
        e->brow+=.15f*neck;
        e->squint+=.08f*neck;
    }
    float inv=eyes/clamp(d,.45f,9)+(e->focusMeters>0?1/e->focusMeters:0);
    e->focusMeters=inv>0?1/inv:0;
    e->yaw-=neck*clamp(.54f*local.x/d,-.265f,.265f);
    e->gazeX+=eyes*clamp(local.x/d*10.9f,-5.6f,5.6f);
    e->gazeZ+=eyes*clamp(local.z/d*10.9f,-1.72f,1.72f);
}
// Look into the next section of the detour before stepping. Start the
// eye movement ahead of the neck, then return attention to the handles.
static void lookAhead(Expression *e,const Beat *b,const Route *r,int frame,Pose pose){
    float duration=r->carry.seconds;
    float t=(float)(frame-b->first)*duration/(b->last-b->first);
    Vec target=carrierAt(b,r,(t+.82f)/duration).position;
    Vec ahead=turn(sub(target,pose.position),-pose.angle);
    float drift=ahead.x/root(dot(ahead,ahead)+.011f);
    float eyes=ease((t-2.06f)/.27f)*ease((duration-t-2.40f)/.33f);
    float neck=ease((t-2.18f)/.45f)*ease((duration-t-2.26f)/.52f);
    e->yaw-=.31f*neck*drift;
    e->gazeX+=6.45f*eyes*drift;
    e->focusMeters=eyes*1.26f;
}
// Scan for pedestrians during a planned transfer to double support. Use
// the same sight lines and eye/neck separation as a spoken exchange. The
// short anticipation fits inside the gait planner's committed horizon.
static void watchCrossing(Expression *e,const Project *p,int i,int frame,Pose pose,
    const WalkPlan *walk,int first,float *eyeRemaining,float *neckRemaining){
    int step=firstPause(walk);
    if(step<0)return;
    for(int j=step+1;j<walk->count;j++)if(walk->pause[j]&&
        (frame-first)*BALANCE_HZ>=p->fps*(walkStepStart(walk,j)-140))step=j;
    int start=walkStepStart(walk,step);
    float t=(float)(frame-first)/p->fps-(float)start/BALANCE_HZ;
    float left=.25f*walk->pause[step]-t;
    float eyes=ease((t+.58f)/.20f)*ease((left+.06f)/.29f);
    float neck=ease((t+.45f)/.34f)*ease((left+.24f)/.43f);
    if(eyes+neck<=0)return;
    float weight[OBJECTS]={0},sum=0;
    for(int j=0;j<p->count;j++){
        const Object *o=p->obj+j;
        if(i==j||o->type!=ACTOR||!o->walk||o->count<2)continue;
        Vec point=stagePose(p,o,frame,NULL).position;
        Vec d=turn(sub(point,pose.position),-pose.angle);
        Vec motion=turn(sub(point,stagePose(p,o,maxI(0,frame-p->fps/4),NULL).position),-pose.angle);
        // Fade distant and nearly parallel traffic instead of switching
        // the head instantaneously when the nearest actor changes.
        float proximity=ease((3.1f-root(dot(d,d)))/1.25f)*ease(d.y/.55f);
        weight[j]=proximity*ease(magnitude(motion.x)/.12f);
        sum+=weight[j];
    }
    if(sum<=0)return;
    float total=clamp(sum,0,1);
    for(int j=0;j<p->count;j++)if(weight[j]>0){
        float fraction=total*weight[j]/sum;
        attend(e,p,i,frame,pose,p->obj[j].id,eyes*fraction*(*eyeRemaining),neck*fraction*(*neckRemaining),FALSE);
    }
    *eyeRemaining*=1-eyes*total;
    *neckRemaining*=1-neck*total;
}
static void fixation(Expression *e,const Project *p,int i,int frame,Pose pose){
    float eyeRemaining=1,neckRemaining=1;
    int role=p->obj[i].id;
    for(int j=p->drama.count-1;j>=0;j--){
        const Beat *b=p->drama.beats+j;
        if(frame<b->first)continue;
        float past=(float)(frame-b->last)/p->fps;
        if(past>.72f)break;
        BOOL hearing=b->actor!=role;
        if(!hearing&&b->action==WALK_TO&&past<=0)
            watchCrossing(e,p,i,frame,pose,&p->routes[j].walk,b->first,&eyeRemaining,&neckRemaining);
        if(!hearing&&b->action==HAUL&&frame<=b->last){
            lookAhead(e,b,p->routes+j,frame,pose);break;
        }
        if(hearing&&b->action==HAUL&&dropped(p->routes+j)&&past<=0){
            const Route *r=p->routes+j;
            float age=looseAge(r,(float)(frame-b->first)/(b->last-b->first));
            float track=ease((age-.065f)/.29f)*ease((2.24f-age)/.71f);
            if(track>0&&sawAction(p,role,b,pose.position)){
                e->pitch-=.40f*track;
                e->gazeZ-=4.9f*track;
                e->brow+=.23f*track;
            }
        }
        if(hearing&&!*b->line&&b->action!=GREET&&b->action!=APPROACH&&b->action!=STAND_UP&&b->action!=HAUL)continue;
        int target=hearing?b->actor:b->target>0?b->target:p->reactions[j].next;
        if(target<=0||target==role)continue;
        float dt=(float)(minI(frame,b->last)-b->first)/p->fps;
        float eyes=ease((dt-(hearing?.063f:.022f))/(hearing?.183f:.159f));
        float head=ease((dt-(hearing?.159f:.105f))/.34f);
        float release=ease((.72f-past)/.48f);
        if(hearing&&j>0&&b->target==role&&p->drama.beats[j-1].actor==role&&
           p->drama.beats[j-1].action==HAUL&&dropped(p->routes+j-1)){
            // A voice from the side draws the startled carrier's eyes
            // up from the fallen box before the head catches up.
            int speaker=findObject(p,target);
            Vec toward=turn(sub(stagePose(p,p->obj+speaker,frame,NULL).position,pose.position),-pose.angle);
            float direction=toward.x/root(dot(toward,toward)+.01f);
            e->pitch-=.46f*(1-head)*release;
            e->gazeZ-=5.2f*(1-eyes)*release;
            e->yaw-=.64f*direction*head*release;
            e->gazeX+=9.7f*direction*eyes*release;
        }else attend(e,p,i,frame,pose,target,eyes*eyeRemaining*release,head*neckRemaining*release,hearing);
        eyeRemaining*=1-eyes;neckRemaining*=1-head;
        if(eyeRemaining+neckRemaining<=0)break;
    }
    // Counter-rotate in the local head frame during a tracked head turn.
    e->gazeX=clamp(e->gazeX+10.9f*e->yaw,-3.45f,3.45f);
}
float focusYaw(const Project *p,int index,int frame,Pose pose){
    Expression e={0};
    fixation(&e,p,index,frame,pose);
    return e.yaw;
}
// Solve the paired drives once per actor and frame. The cheek and the
// corner of the mouth have different responses even within one smile.
static void actuate(Expression *e,float lead){
    float smile=clamp(e->smile,0,1),frown=clamp(-e->smile,0,1);
    e->purse=e->round*(1-.55f*smile);
    e->mentalis=clamp(.57f*frown+.46f*e->press+.19f*e->round+.32f*e->dentalCurl,0,1);
    float angle=.096f*e->jaw;
    e->jawSin=sine(angle);e->jawCos=cosine(angle);
    for(int j=0;j<2;j++){
        float side=j?1.f:-1.f;
        float phase=1+side*lead;
        Muscles *a=e->muscle+j;
        a->frontalis=clamp(e->brow+.88f*side*e->asymmetry,-.62f,1.16f);
        a->corrugator=clamp(-e->inner+.22f*frown,-1,1);
        a->orbital=clamp(.77f*e->squint+.31f*smile*phase-.06f*e->cheekLoad,-1,1);
        a->zygomatic=clamp(smile*phase,0,1.1f);
        a->levator=clamp(.7f*smile+.28f*e->jaw+.31f*e->flare,0,1)*phase;
        a->risorius=clamp(.47f*smile+.77f*e->spread-.32f*e->round,0,1);
        a->depressor=clamp(frown*(2-phase)+.10f*e->jaw,0,1);
        a->cheek=clamp(.69f*a->zygomatic+.28f*a->orbital+.17f*a->levator
            -.23f*a->depressor-.14f*e->cheekLoad,-.55f,1.12f);
        a->lipRing=clamp(.68f*e->purse+.48f*e->press+.21f*e->lipLead
            -.15f*a->risorius,0,1);
    }
}
void resolveExpression(Expression *e){
    e->jaw=clamp(e->jaw,0,1);
    e->inhalation=clamp(e->inhalation,0,1);
    e->lidDrop=clamp(e->lidDrop,0,1);
    actuate(e,e->lead);
}
Vec jawPoint(const Expression *e,Vec rest){
    if(e->jaw<=0)return rest;
    // Hinge in the local head frame. The condyles glide slightly forward.
    Vec pivot=e->hinge.z?e->hinge:vec(0,-.015f,.090f);
    float y=rest.y-pivot.y,z=rest.z-pivot.z;
    return vec(rest.x,y*e->jawCos+z*e->jawSin+pivot.y+.0014f*e->jaw*e->jaw,
        z*e->jawCos-y*e->jawSin+pivot.z);
}
Expression expressionAt(const Project *p,int index,int frame,Pose pose,const Beat *beat){
    Expression e={0};
    if(!p->drama.count)return e;
    const Object *o=p->obj+index;
    // The same role keeps its timing through cuts, seeks and replays.
    U32 seed=(U32)p->profiles[index].photo;
    if(!seed)seed=(U32)o->id*2654435761u;
    float gain=.89f+.18f*(float)(seed&255)/255;
    float side=(seed&256)?1.f:-1.f;
    int role=o->id;
    fixation(&e,p,index,frame,pose);
    float rate=1.f/p->fps,remaining=1;
    for(int j=p->drama.count-1;j>=0;j--){
        const Beat *b=p->drama.beats+j;
        if(frame<b->first)continue;
        if((frame-b->last)*rate>1.3f)break;
        if(b->actor!=role)continue;
        const Reaction *r=p->reactions+j;
        // Crossfade from the previous reaction across consecutive turns.
        // Very short beats return only the fraction they reached on screen.
        float attack=ease((minI(frame,b->last)-b->first)*rate*3.1f);
        float fade=ease((1.3f-(frame-b->last)*rate)/1.07f);
        float strength=gain*attack*fade*remaining;
        Affect a=emotion(r->mood,b);
        e.smile+=a.smile*strength;
        e.brow+=a.brow*strength;
        e.inner+=a.inner*strength;
        e.squint+=a.squint*strength;
        e.asymmetry+=a.asymmetry*strength*side;
        remaining*=1-attack;
        if(remaining<=0)break;
    }
    float delay=microAct(&e,p,index,frame,pose,beat,seed);
    if(beat){
        float duration=maxI(1,beat->last-beat->first)*rate;
        float t=clamp((frame-beat->first)*rate/duration,0,1);
        float weight=ease(t*7)*ease((1-t)*7);
        if(beat->actor==role){
            float seconds=duration-delay;
            float elapsed=t*duration-delay;
            float spoken=clamp(elapsed/seconds,0,1);
            float press=e.press;
            e.press=0;
            speak(&e,beat->line,spoken,seconds,gain);
            e.press=clamp(e.press+press*(1-e.jaw),0,1);
            // Anticipation at the mouth and delayed mass in the cheek.
            // Evaluate in time rather than sampling previous rendered frames.
            Expression prior={0},next={0};
            speak(&prior,beat->line,(elapsed-.067f)/seconds,seconds,gain);
            speak(&next,beat->line,(elapsed+.058f)/seconds,seconds,gain);
            float settle=ease((duration-t*duration)/.102f);
            e.cheekLoad=settle*(.68f*prior.jaw+.32f*e.jaw);
            e.lipLead=ease(t*duration/.074f)*clamp(next.round+.74f*next.press,0,1);
            e.brow+=.14f*e.jaw;
        }
        if(*beat->line&&(beat->actor==role||e.focusMeters>0)){
            BOOL listening=beat->actor!=role;
            float elapsed=(frame-beat->first)*rate;
            float phase=noiseAt(seed,beat->first);
            float accent=bell(t-(.32f+.07f*phase),.17f);
            float release=bell(t-.74f,.22f);
            // Pitch and tilt are applied about the neck after building
            // the body. Listeners acknowledge a phrase slightly later.
            float nod=listening?-.037f*bell(t-.64f,.16f)+.011f*bell(t-.80f,.17f):
                (.014f*e.brow+.015f*e.smile-.024f)*accent+.015f*release-.012f*e.jaw;
            float pitch=nod+.006f*sine(elapsed*4.1f+phase);
            e.pitch+=weight*pitch;
            e.roll+=weight*(.027f*e.asymmetry+.012f*side*release+.009f*phase*accent);
            // Fixate, then saccade. The eyes counter-rotate a little
            // during a nod, even if the partner remains stationary.
            float time=frame*rate;
            float search=e.focusMeters>0?.52f:1;
            e.gazeX+=weight*search*.43f*glance(seed,time);
            e.gazeZ+=weight*search*.21f*glance(seed^0x13acu,time);
            e.brow+=weight*(listening?.072f*release:.088f*accent);
            e.flare=weight*(.44f*e.jaw+.21f*e.smile+.19f*accent+.08f*sine(3.7f*time));
        }
    }
    e.gazeX=clamp(e.gazeX,-3.8f,3.8f);
    // The final nod may outlive its line. Release its counter-rotation
    // with the neck instead of dropping it at the subtitle boundary.
    e.gazeZ=clamp(e.gazeZ-9*e.pitch,-2.1f,2.1f);
    float lead=.06f*side*(.55f+.45f*sine(frame*rate*5))+.10f*e.asymmetry;
    e.lead=lead;
    resolveExpression(&e);
    return e;
}



// The paired mentalis fibres run from the lower incisor bed to the
// superficial chin pad. Their inserting ends rotate with the mandible.
// Fade out above the labiomental groove to preserve lip contact.
static Vec chinPull(const FacialFrame *face,const Expression *e,float x,float z,float sign){
    if(!e->mentalis||x>=20||z>=face->lip.z-3)return vec(0,0,0);
    float axis=ease(x/6);
    Vec opposite=face->bone.side[sign<0].body;
    opposite.x=-opposite.x;
    Vec bed=mixV(opposite,face->bone.side[sign>0].body,.5f+.5f*axis);
    Vec origin=mixV(face->chin,bed,.35f);
    origin.z=face->lip.z-8;
    Vec end=add(face->chin,vec(sign*5,9,1));
    Vec path=sub(origin,end);
    float length=root(dot(path,path));
    if(length<2)return vec(0,0,0);
    float pull=e->mentalis*clamp(.14f*length,0,2.65f);
    float bulge=(1/root(1-pull/length)-1)*9;
    float w=bell(x-4,16)*bell(z-end.z,16)*ease((face->lip.z-z-3)/7);
    // Blend across the symphysis so the two bellies meet smoothly.
    w+=.22f*bell(x,5)*bell(z-end.z,13)*ease((face->lip.z-z-3)/7);
    Vec d=mul(path,pull/length);
    d.x*=axis;
    d.y=bulge-.23f*d.y;
    if(e->jaw>0)d=vec(d.x,d.y*e->jawCos+d.z*e->jawSin,d.z*e->jawCos-d.y*e->jawSin);
    return mul(d,w);
}
// Work on actual skin vertices, preserving rest-space texture anchors.
// All dimensions below are in mm. Both sides of the split lip ring
// receive identical offsets except where the mouth opens.
Vec expressPoint(const Expression *e,const FacialFrame *face,Vec rest,float rowZ,BOOL lower,const Features *f,
    float eyeCenter,float opening){
    // The mandibular angle can be behind the frontal skin mask. Blend
    // into the jaw rotation there to keep the profile attached in speech.
    const FaceSide *support=face->side+(rest.x>0);
    Vec jawMove=vec(0,0,0);
    if(lower&&e->jaw>0){
        float height=ease((f->lipZ-rowZ*1000)/20);
        float lateral=ease((magnitude(rest.x)*1000-magnitude(support->angle.x)+17)/22);
        float plane=ease((rest.y*1000-support->angle.y+32)/35);
        jawMove=mul(sub(jawPoint(e,rest),rest),height*lateral*plane);
    }
    if(rest.y<=.018f)return add(rest,jawMove);
    float front=ease((rest.y-.018f)*42);
    float x=magnitude(rest.x)*1000,z=rowZ*1000;
    float side=rest.x<0?-1.f:1.f;
    const Muscles *m=&e->muscle[rest.x>0];
    float eye=z-f->eyeZ,dx=x-eyeCenter;
    float mouth=z-f->lipZ,width=f->mouth?(float)f->mouth:25.f;
    Vec move={0};
    // The floor of the mouth lifts toward the mandible at deglutition.
    if(e->swallow&&mouth<-8){
        float floor=bell(x,28)*bell(z-11,21)*e->swallow;
        move.y-=1.16f*floor;
        move.z+=1.54f*floor;
    }
    if(eye> -34&&eye<48){
        float inner=bell(dx+11,18);
        float brow=bell(dx,29)*bell(eye-f->brow,16)*ease((eye-2)*.11f);
        float browAction=3.9f*m->frontalis+4*inner*e->inner;
        move.z+=browAction*brow;
        float groove=bell(x-7,7)*bell(eye-f->brow,16);
        move.x-=side*1.95f*m->corrugator*inner*brow;
        move.y+=m->corrugator*(.87f*brow-.57f*groove);
        float fold=bell(eye-f->brow-11,8)*bell(dx,30);
        move.y+=fold*clamp(m->frontalis,0,1)*.37f*sine(.96f*eye-.04f*dx);
        float orbit=bell(eye+11,10)*bell(dx-2,20);
        move.y+=orbit*.75f*m->orbital;
        move.z+=orbit*1.1f*m->orbital;
        float gap=clamp(f->lid*.6f,5,7);
        float mask=ease((24-magnitude(dx))*.125f)*ease((17-magnitude(eye))/(17-gap));
        float close=1-opening;
        float lid=clamp(eye,-gap,gap);
        // Bias squint and surprise toward the lid margins. Moving the
        // entire iris by the same factor stretches it vertically.
        float margin=.10f+.18f*ease(magnitude(lid)/gap);
        move.z-=mask*(.98f*close*(lid+.54f*gap)+opening*(margin*e->squint*lid-.2f*e->gazeZ));
        move.y+=mask*close*.8f;
    }
    float smile=e->smile;
    // A fitted fibre lifts the alar base. Only lateral flare and the
    // surface fold are added here. The fold lengthens
    // towards the mouth corner as the cheek rises on a smile.
    if(x<42&&z>f->lipZ&&z<f->noseZ+15){
        float n=z-f->noseZ,dxWing=x-f->wing;
        float wing=bell(dxWing+2,9)*bell(n+7,12);
        move.x+=side*(e->flare+.65f*smile)*wing;
        float furrow=bell(dxWing-3+.39f*(n+9),6.2f)*bell(n+16,16);
        move.y-=furrow*(.83f*smile+.38f*e->squint);
    }
    if(eye< -8&&mouth> -29&&x<72){
        Vec pull=musclePull(support,mul(rest,1000));
        // Blend the two half-faces into a single centreline.
        move=add(move,mul(pull,ease(x/10)*ease((-eye-8)/8)*ease((mouth+29)/9)*ease((72-x)/9)));
    }
    // Evaluate transport before taking surface derivatives for the
    // thickness correction. Keep the photo anchored to the rest position.
    move=add(move,movePad(face,mul(rest,1000),f,e));
    if(mouth<30){
        // A relaxed centre and the outward pull of the cheeks form a
        // broad smile. Preserve the bow of the upper lip at the midline.
        float u=clamp(x/width,0,1);
        float corner=ease((u-.19f)/.81f)*bell(x>width?x-width:0,22)*bell(mouth,25);
        float lip=bell(x,width+9)*bell(mouth,17);
        float positive=clamp(smile,0,1);
        float purse=e->purse;
        float seal=bell(x,width)*bell(mouth,9);
        move.y+=e->press*.80f*seal;
        move.z-=e->press*mouth*.18f*seal;
        move.x-=side*(3.45f*purse+.81f*m->depressor)*corner;
        move.z+=corner*side*.51f*e->asymmetry;
        move.z+=positive*lip*(.72f+.46f*e->jaw);
        move.y+=lip*2.65f*purse-corner*1.6f*smile;
        move.y-=bell(x-width-2,8)*bell(mouth-2,8)*positive*1.02f;
        float arc=ease((1-u*u)*(1.05f-.33f*purse))*(1-.16f*u*u);
        // Carry the stretch across the lower lip before it reaches
        // the corners. The upper arch follows the levator independently.
        float draw=e->jaw*(1-purse)*ease((1-u)*2.7f);
        float lowerArc=arc+(1-arc)*.38f*draw;
        // Rotate the vermilion out of the slit as the jaw opens. The
        // paired lower lobes spread under tension. Both halves share
        // the same closed contact line, including during a bilabial.
        if(u<1&&mouth>-16&&mouth<16){
            float height=clamp(f->lip*.50f,4.2f,8);
            float radial=magnitude(mouth)/height;
            // Lag against the same delayed speech load as the cheek.
            // Roll the contact margin back into place as the mouth
            // closes, before a following rounded sound is released.
            float speed=clamp(e->jaw-e->cheekLoad,-.62f,.62f);
            float advance=e->lipLead*(1-e->press);
            float roll=bell(radial-(lower?.51f:.39f)-.13f*speed+.09f*advance,.68f);
            float bow=bell(x-5,4.7f)-.55f*bell(x,3.6f);
            float pad=lower?.84f+.22f*bell(x-6,6):.87f+.21f*bow;
            float open=(lower?lowerArc:arc)*e->jaw;
            // The lower vermilion tucks toward the upper incisors while
            // the elevator exposes the edge above it. Vanish at either
            // commissure and at full closure, including a cut to silence.
            float friction=e->dentalCurl*ease(open/.14f)*arc*bell(radial,1.5f);
            move.y-=friction*(lower?1.84f:.18f);
            move.z+=friction*(lower?.75f:.61f);
            // The moving lip bed supplies the rotation. Local surface
            // strain drives the remaining thickness in conserveCheek.
            float rounded=.48f*m->lipRing+.18f*e->press+.27f*advance;
            float tension=.16f*m->risorius+.09f*m->zygomatic;
            float bulge=arc*(rounded-tension)*ease(radial*2)+open*(lower?1.22f:.91f);
            move.y+=pad*roll*bulge+arc*.55f*m->lipRing*bell(mouth,6);
            float curl=arc*bell(mouth,6)*(.37f*bow-.21f*bell(x,3));
            move.z+=curl*((lower?.08f:1.f)*e->jaw+.6f*e->purse);
            move.z+=(lower?1.f:-1.f)*open*roll*pad*.46f;
        }
        if(lower){
            float jaw=ease(-mouth/19);
            Vec delta=mul(sub(jawPoint(e,rest),rest),1000);
            move.z+=delta.z*(jaw+lowerArc*(1-jaw)*.94f);
            move.y+=delta.y*(jaw+lowerArc*(1-jaw)*.55f);
            move=add(move,chinPull(face,e,x,z,side));
        }else{
            float lift=(1.8f+.61f*positive+.19f*bell(x-6,7))*arc;
            move.z+=e->jaw*lift*ease((16-mouth)/16);
        }
    }
    return add(add(rest,mul(jawMove,1-front)),mul(move,.001f*front));
}

// The observable displacement already contains the jaw hinge, muscle
// shortening and impact lag. Integrate two masses relative to these moving
// supports, adding only the transient residual to the fitted geometry.
// This makes a sustained expression settle back to the fitted face.
typedef struct { Vec upper,lower; } PadPair;
typedef struct { PadPair position,velocity; } PadMotion;
enum { UPPER_K=2370, LOWER_K=1210, SHEAR_K=340 };
static PadPair equilibrium(PadPair goal){
    float k=SHEAR_K/(1.f+(float)SHEAR_K/UPPER_K+(float)SHEAR_K/LOWER_K);
    Vec shear=mul(sub(goal.lower,goal.upper),k);
    return (PadPair){add(goal.upper,mul(shear,1.f/UPPER_K)),sub(goal.lower,mul(shear,1.f/LOWER_K))};
}
static Vec respond(Vec error,Vec velocity,Vec coupling,float spring,float damping,float dt){
    Vec a=add(mul(error,-spring),coupling);
    return mul(add(velocity,mul(a,dt)),1/(1+damping*dt));
}
static void relaxPads(PadMotion *s,PadPair goal,float dt){
    Vec upper=sub(s->position.upper,goal.upper),lower=sub(s->position.lower,goal.lower);
    Vec shear=mul(sub(s->position.lower,s->position.upper),SHEAR_K);
    // Tissue over the malar bone follows faster than the mobile lower
    // compartment. Equal and opposite shear transmits their difference.
    s->velocity.upper=respond(upper,s->velocity.upper,shear,UPPER_K,56,dt);
    s->velocity.lower=respond(lower,s->velocity.lower,mul(shear,-1),LOWER_K,32,dt);
    s->position.upper=add(s->position.upper,mul(s->velocity.upper,dt));
    s->position.lower=add(s->position.lower,mul(s->velocity.lower,dt));
}
static Vec residual(Vec position,Vec goal,float response){
    Vec d=mul(sub(position,goal),response);
    return mul(d,1/root(1+dot(d,d)/.81f));
}
// The input curve is sampled on the shot clock. Use the same stimulus
// for every camera, including live speech and the recovery breath.
static PadPair padTarget(const Expression *e,const LifeSample *life,int frame,int fps,int appearance){
    float chest=.5f+.43f*sine(1.64f*frame/fps+appearance+life->breath);
    float jaw=e->jaw+(1-e->jaw)*life->pant*(1-.72f*life->flinch)*(.18f+.64f*chest)*(1-e->press);
    float lift=.5f*(e->muscle[0].cheek+e->muscle[1].cheek);
    float close=life->flinch+.35f*life->bracing;
    PadPair drive={vec(0,1.4f*lift-.51f*jaw,2.24f*lift+.67f*close),
        vec(0,.64f*lift-1.34f*jaw-.65f*e->round,.66f*lift-2.67f*jaw+.9f*life->swallow)};
    return drive;
}
void facialDynamics(Rig *r,const Project *p,int index,int frame){
    if(frame<=0||frame>=p->frames)return;
    const Object *o=p->obj+index;
    const LifeSample *track=lifeTrack(p,index);
    int fps=p->fps,first=maxI(0,frame-(fps+2)/3);
    int steps=(DROP_HZ+fps-1)/fps;
    float dt=1.f/(steps*fps);
    PadMotion s={0};
    PadPair previous={0};
    float priorGaze=0;
    // Work entirely from the most recent third of a second. A held rise
    // has already been rebased to its new mark, so never request history
    // from that transformed scene. Fade impact input before the handoff.
    BOOL falling=r->drop&&r->action&&frame<r->action->last;
    for(int j=first;j<=frame;j++){
        Pose pose=stagePose(p,o,j,NULL);
        Expression source=expressionAt(p,index,j,pose,speakingAt(p,j));
        if(j==frame-1)priorGaze=source.gazeZ;
        if(j==frame)r->expression.lidLag=clamp((priorGaze-source.gazeZ)*(.017f*fps),-.54f,.54f);
        PadPair goal=padTarget(&source,track+j,j,fps,o->appearance);
        if(falling&&j>=r->action->first){
            int tick=((j-r->action->first)*DROP_HZ+fps/2)/fps;
            const DropSample *sample=dropAt(&r->drop->scene,tick);
            if(sample){
                Vec impulse=mul(sample->cheekLag,1000*ease((r->action->last-j)*5.f/fps));
                goal.upper=add(goal.upper,impulse);
                goal.lower=add(goal.lower,impulse);
            }
        }
        if(j==first)s.position=equilibrium(goal);
        else for(int step=1;step<=steps;step++){
            float t=(float)step/steps;
            PadPair at={mixV(previous.upper,goal.upper,t),mixV(previous.lower,goal.lower,t)};
            relaxPads(&s,at,dt);
        }
        previous=goal;
    }
    PadPair expected=equilibrium(previous);
    r->expression.upperRecoil=residual(s.position.upper,expected.upper,.40f);
    r->expression.lowerRecoil=residual(s.position.lower,expected.lower,.54f);
}
static BOOL recoilTest(void){
    PadPair rest={0},goal={.lower={1.2f,-.8f,1.7f}};
    PadMotion s={0};
    float peak=0,trough=0,upper=0;
    for(int i=0;i<120;i++){
        relaxPads(&s,i<12?goal:rest,1.f/240);
        if(s.position.upper.z>upper)upper=s.position.upper.z;
        if(s.position.lower.z>peak)peak=s.position.lower.z;
        if(s.position.lower.z<trough)trough=s.position.lower.z;
        if(i==11&&!(s.position.lower.x>.2f&&s.position.lower.y<-.1f&&
            s.position.upper.z<s.position.lower.z))return FALSE;
    }
    if(peak>2.1f||peak<.5f||upper<.015f||trough>-.02f||dot(s.position.lower,s.position.lower)>.0001f)return FALSE;
    PadPair fixed=equilibrium(goal);
    s=(PadMotion){.position=fixed};
    for(int i=0;i<80;i++)relaxPads(&s,goal,1.f/240);
    Vec delta=sub(s.position.upper,fixed.upper),d=sub(s.position.lower,fixed.lower);
    if(dot(delta,delta)+dot(d,d)>1.e-9f)return FALSE;
    Vec bounded=residual(vec(20,20,20),vec(0,0,0),.54f);
    if(dot(bounded,bounded)>.811f)return FALSE;
    WCHAR line[124];
    wsprintfW(line,L"Fascia: 50 ms lower pad pulse, travel %d um, transfer %d um, rebound %d um\r\n",
        (int)(1000*peak),(int)(1000*upper),(int)(-1000*trough));
    logLine(line);
    return TRUE;
}
static BOOL speechContinuity(void){
    // Compare both sides of an exact syllable boundary. The tongue
    // must arrive at the new target without snapping the final step.
    Expression a={0},b={0},c={0};
    speak(&a,L"我你",.49999f,1,1);
    speak(&b,L"我你",.50001f,1,1);
    speak(&c,L"啊妈",.5f,1,1);
    if(magnitude(a.tongueFront-b.tongueFront)>.001f||
       magnitude(a.tongueUp-b.tongueUp)>.001f||magnitude(a.tipSeal-b.tipSeal)>.001f||
       a.tipSeal<.7f||c.jaw||c.press<.99f)return FALSE;
    // At the same instant a coronal, a velar and a labiodental recruit
    // different contacts. A sustained vowel releases every obstruction.
    Expression tip={0},back={0},lip={0},vowel={0};
    speak(&tip,L"天",.17f,1,1);
    speak(&back,L"看",.17f,1,1);
    speak(&lip,L"发",.17f,1,1);
    speak(&vowel,L"发",.72f,1,1);
    if(tip.tipSeal<.98f||tip.dorsalSeal||tip.dentalCurl||
       back.dorsalSeal<.98f||back.tipSeal||back.dentalCurl||
       lip.dentalCurl<.98f||lip.tipSeal||lip.dorsalSeal||
       vowel.dentalCurl||lip.jaw>=vowel.jaw)return FALSE;
    Expression first={0},last={0},peak={0};
    speak(&first,L"啊",1.f/12,.5f,1);
    speak(&last,L"啊",11.f/12,.5f,1);
    speak(&peak,L"啊",.5f,.5f,1);
    return first.jaw<.25f&&last.jaw<first.jaw&&peak.jaw>.8f;
}
// A pant without a speech track must draw the lower cheek towards the
// mandible. A lateral impact then loads the two fitted planes differently
// while the lip seam, bridge and globe remain registered to the skull.
static BOOL padContinuity(Rig *rig,FacialFrame *face){
    const Features *f=rig->features;
    Expression *e=&rig->expression;
    *e=(Expression){.jaw=.7f,.flare=.46f,.exertion=.62f};
    resolveExpression(e);prepareHead(rig,0,face);
    Vec pad=face->side[1].lowPad;
    Vec draw=movePad(face,pad,f,e);
    if(draw.y>-.20f||draw.z>-.20f||dot(draw,draw)>6.25f)return FALSE;
    Vec rest[5]={face->side[0].highPad,face->side[1].highPad,
        vec(31,70,f->eyeZ-8.f),vec(0,80,(float)f->noseZ),face->lip};
    Vec base[5];
    for(int i=0;i<5;i++){
        rest[i]=mul(rest[i],.001f);
        base[i]=expressPoint(e,face,rest[i],rest[i].z,FALSE,f,31,1);
    }
    float left=0,right=0;
    for(int j=1;j<=10;j++){
        e->cheekLag=vec(j*.00025f,0,0);
        prepareHead(rig,0,face);
        for(int i=0;i<5;i++){
            Vec p=expressPoint(e,face,rest[i],rest[i].z,FALSE,f,31,1);
            Vec d=mul(sub(p,base[i]),1000);
            if(i>=2){
                if(dot(d,d)>1.e-8f)return FALSE;
            }else{
                float *last=i?&right:&left;
                if(!(d.x>*last&&d.x-*last<=.251f&&dot(d,d)<=.06251f*j*j))return FALSE;
                *last=d.x;
            }
        }
    }
    if(right<=left+.1f)return FALSE;
    // A load normal to the fitted cheek displaces the centre inward
    // while tissue above it slides up. On release, no render history
    // may remain in either compartment.
    e->cheekLag=vec(0,0,0);
    prepareHead(rig,0,face);
    Vec normal=face->side[1].padNormal,centre=face->side[1].highPad;
    Vec edge=add(centre,vec(0,0,9));
    Vec atRest=movePad(face,centre,f,e),above=movePad(face,edge,f,e);
    e->cheekLag=mul(normal,-.002f);
    prepareHead(rig,0,face);
    Vec core=sub(movePad(face,centre,f,e),atRest);
    Vec slip=sub(movePad(face,edge,f,e),above);
    if(!(dot(core,normal)<-.1f&&dot(core,core)<.42f&&slip.z>.005f))return FALSE;
    e->cheekLag=vec(0,0,0);
    prepareHead(rig,0,face);
    Vec released=sub(movePad(face,edge,f,e),above);
    if(dot(released,released)>1.e-8f)return FALSE;
    WCHAR line[128];
    wsprintfW(line,L"Cheek: gasp draw %d um down %d um, 2500 um impulse shift left/right %d/%d um\r\n",
        (int)(-1000*draw.y),(int)(-1000*draw.z),(int)(left*1000),(int)(right*1000));
    logLine(line);
    return TRUE;
}
// A delayed load must roll the lower lip even at identical jaw angle.
// Anticipation during a bilabial cannot part the contact line.
static BOOL lipRollTest(Rig *rig,FacialFrame *face){
    const Features *f=rig->features;
    Expression *e=&rig->expression;
    *e=(Expression){.jaw=.54f};
    resolveExpression(e);prepareHead(rig,0,face);
    Vec p=vec(.005f,.071f,(f->lipZ-1.8f)*.001f);
    Vec attack=expressPoint(e,face,p,p.z,TRUE,f,31,1);
    e->cheekLoad=.97f;
    Vec release=expressPoint(e,face,p,p.z,TRUE,f,31,1);
    if(!(release.y>attack.y+.00004f&&release.y<attack.y+.00046f))return FALSE;
    // At identical jaw angle a labiodental must tuck the lower lip
    // behind its vowel position without crossing the upper lip.
    e->dentalCurl=1;
    resolveExpression(e);prepareHead(rig,0,face);
    Vec tuck=expressPoint(e,face,p,p.z,TRUE,f,31,1);
    if(tuck.y>=release.y-.00091f||tuck.z<=release.z)return FALSE;
    for(int i=0;i<=10;i++){
        e->jaw=.1f*i;
        resolveExpression(e);prepareHead(rig,0,face);
        for(int k=-f->mouth;k<=f->mouth;k++){
            p=vec(.001f*k,.071f,.001f*f->lipZ);
            Vec a=expressPoint(e,face,p,p.z,TRUE,f,31,1);
            Vec b=expressPoint(e,face,p,p.z,FALSE,f,31,1);
            if(a.z>b.z||(!i&&a.z!=b.z))return FALSE;
        }
    }
    *e=(Expression){.press=1,.round=.33f,.lipLead=.84f,.cheekLoad=.56f};
    resolveExpression(e);prepareHead(rig,0,face);
    for(int j=-f->mouth;j<=f->mouth;j++){
        p=vec(.001f*j,.071f,.001f*f->lipZ);
        Vec a=expressPoint(e,face,p,p.z,TRUE,f,31,1);
        Vec b=expressPoint(e,face,p,p.z,FALSE,f,31,1);
        Vec gap=sub(a,b);
        if(dot(gap,gap)>1.e-14f)return FALSE;
    }
    return TRUE;
}
BOOL muscleTest(void){
    if(!speechContinuity()||!recoilTest())return FALSE;
    Features f={111,10,15,70,14,36,23,12,0,0};
    Vec corner=vec(.023f,.066f,.036f);
    Rig rig={0};Shape shape={0};FacialFrame face;
    rig.features=&f;rig.shape=&shape;
    Expression *e=&rig.expression;
    prepareHead(&rig,0,&face);
    Vec neutral=expressPoint(e,&face,corner,corner.z,FALSE,&f,31,1);
    if(neutral.z!=corner.z||neutral.x!=corner.x)return FALSE;
    e->smile=1;
    actuate(e,.09f);prepareHead(&rig,0,&face);
    Vec right=expressPoint(e,&face,corner,corner.z,FALSE,&f,31,1);
    Vec left=expressPoint(e,&face,vec(-corner.x,corner.y,corner.z),corner.z,FALSE,&f,31,1);
    if(!(right.z>left.z&&left.z>corner.z&&right.x>corner.x))return FALSE;
    Vec before=movePad(&face,face.side[1].highPad,&f,e);
    Vec axis=face.side[1].line[SMILE_LINE].axis;
    float angle=face.side[1].angle.x;
    if(before.z<=0)return FALSE;
    f.cheekOffset=4;f.eyeZ=116;shape.jaw=116;shape.eyes=110;
    prepareHead(&rig,0,&face);
    Vec after=movePad(&face,face.side[1].highPad,&f,e);
    if(after.z<=before.z||face.side[1].angle.x<=angle||e->hinge.z<.094f||
        dot(axis,face.side[1].line[SMILE_LINE].axis)>.99999f)return FALSE;
    f.cheekOffset=0;f.eyeZ=111;shape=(Shape){0};
    e->smile=-1;actuate(e,0);prepareHead(&rig,0,&face);
    if(expressPoint(e,&face,corner,corner.z,FALSE,&f,31,1).z>=corner.z)return FALSE;
    Vec chin=chinPull(&face,e,4,face.chin.z+1,1);
    Vec contact=chinPull(&face,e,4,face.lip.z,1);
    if(!(chin.z>.25f&&chin.z<2.65f&&chin.y>0)||dot(contact,contact))return FALSE;
    for(int k=0;k<=10;k++){
        e->jaw=k*.1f;actuate(e,0);prepareHead(&rig,0,&face);
        for(int x=0;x<=30;x++){
            Vec p=vec(x*.001f,.070f,.036f);
            Vec a=expressPoint(e,&face,p,p.z,FALSE,&f,31,1);
            Vec b=expressPoint(e,&face,p,p.z,TRUE,&f,31,1);
            if(a.z<b.z||((!k||x>=23)&&a.z!=b.z))return FALSE;
        }
    }
    return lipRollTest(&rig,&face)&&padContinuity(&rig,&face);
}
