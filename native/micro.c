#include "expression.h"
#include "drama.h"
#include "anatomy.h"

// A cue is reconstructed at the time it was perceived. It may outlive a
// beat, but it must not depend on future beats or the order of rendering.
static float fade(float t){
    t=clamp(t,0,1);
    return t*t*(3-2*t);
}
static float pulse(float time,float start,float rise,float hold,float fall){
    float t=time-start;
    return fade(t/rise)*(1-fade((t-rise-hold)/fall));
}
// Locale-independent case pairs. Do not let the workstation locale
// change a saved performance.
static WCHAR fold(WCHAR c){
    if(c==0x401)return 0x451;
    if((c>=L'A'&&c<=L'Z')||(c>=0xc0&&c<=0xde&&c!=0xd7)||
       (c>=0x410&&c<=0x42f)||(c>=0x391&&c<=0x3ab))return (WCHAR)(c+32);
    return c;
}
static BOOL has(const WCHAR *s,const WCHAR *word){
    for(;*s;s++){
        int j=0;
        while(word[j]&&fold(s[j])==word[j])j++;
        if(!word[j])return TRUE;
    }
    return FALSE;
}
static float unease(const WCHAR *s){
    if(has(s,L"不害怕")||has(s,L"不再害怕")||has(s,L"不紧张")||has(s,L"not afraid")||
       has(s,L"no tengo miedo")||has(s,L"не боюсь"))return 0;
    if(has(s,L"担心")||has(s,L"害怕")||has(s,L"失去")||has(s,L"愧疚")||
       has(s,L"紧张")||has(s,L"不安")||has(s,L"后悔")||has(s,L"犹豫")||
       has(s,L"迟疑")||has(s,L"难过")||has(s,L"afraid")||has(s,L"nervous")||
       has(s,L"anxious")||has(s,L"hesitat")||has(s,L"怖い")||has(s,L"두려")||
       has(s,L"miedo")||has(s,L"medo")||has(s,L"peur")||has(s,L"angst")||
       has(s,L"боюсь")||has(s,L"страш")||has(s,L"خائف"))return 1;
    return 0;
}
static BOOL paired(WCHAR c){
    return (c>=0x4e00&&c<=0x9fff)||(c>=0x3041&&c<=0x30fa)||(c>=0xac00&&c<=0xd7a3);
}
static BOOL letter(WCHAR c){
    c=fold(c);
    return (c>='a'&&c<='z')||(c>=0xdf&&c<=0xff&&c!=0xf7)||(c>=0x3ac&&c<=0x3ce)||
        (c>=0x430&&c<=0x451)||(c>=0x621&&c<=0x63a)||(c>=0x641&&c<=0x64a);
}
static BOOL filler(const WCHAR *word,int n){
    static const WCHAR *const common[]={L"this",L"that",L"what",L"when",L"with",
        L"will",L"your",L"have",L"would",L"they",L"there",L"about",L"para",L"vous"};
    for(int i=0;i<COUNT(common);i++){
        int k=0;
        while(k<n&&common[i][k]==fold(word[k]))k++;
        if(k==n&&!common[i][k])return TRUE;
    }
    return FALSE;
}
// Interpret a shared CJK character pair or a whole word as
// a possible reminder. No transcription of the memory goes into a cue.
static BOOL recalls(const WCHAR *s,const WCHAR *line){
    if(!*s)return FALSE;
    for(int j=0;line[j];j++){
        int n=0;
        if(paired(line[j])&&paired(line[j+1])){
            if(line[j]==L'我'||line[j]==L'你'||line[j]==L'的'||line[j+1]==L'了')continue;
            n=2;
        }else if(letter(line[j])&&(!j||!letter(line[j-1]))){
            while(letter(line[j+n]))n++;
            if(n<4||filler(line+j,n))continue;
        }else continue;
        for(int k=0;s[k];k++){
            if(n>2&&k&&letter(s[k-1]))continue;
            int u=0;
            while(u<n&&fold(s[k+u])==fold(line[j+u]))u++;
            if(u==n&&(n==2||!letter(s[k+n])))return TRUE;
        }
    }
    return FALSE;
}
static float reminder(const WCHAR *memory,const WCHAR *words){
    if(!recalls(memory,words))return 0;
    return unease(memory)?1.f:-.45f;
}
static float recallAt(const Project *p,int i,int j,const WCHAR *words){
    int actor=p->obj[i].id;
    // The most recent relevant personal entry takes precedence.
    for(int k=j-1;k>=0;k--){
        const Beat *old=p->drama.beats+k;
        if(old->actor!=actor||old->last>=p->drama.beats[j].first)continue;
        float score=reminder(old->memory,words);
        if(score)return score;
    }
    float value=reminder(p->drama.roles[i].memory,words);
    if(value)return value;
    // Continuity notes also contain public dialogue. Read each of the
    // actor's own retained memory records in isolation.
    const WCHAR *s=p->prior[i].notes;
    for(;*s;s++)if(s[0]==L'我'&&s[1]==L'的'&&s[2]==L'记'&&s[3]==L'忆'&&s[4]==L'「'){
        WCHAR record[128];
        int k=0;
        s+=5;
        while(*s&&*s!=L'」'&&k<COUNT(record)-1)record[k++]=*s++;
        record[k]=0;
        float score=reminder(record,words);
        if(score)value=score;
        if(!*s)break;
    }
    return value;
}
static float visibleCue(const Project *p,int i,const Beat *b,int frame,Pose pose,Vec d){
    Vec a=pose.position;
    a.z+=1.55f-.45f*sittingAt(p,p->obj[i].id,frame,NULL);
    d.z+=1.55f-.45f*sittingAt(p,b->actor,frame,NULL);
    Vec offset=sub(d,a);
    float r2=dot(offset,offset);
    if(r2>81||turn(offset,-pose.angle).y<=0||!canObserve(p,frame,a,d))return 0;
    return fade((81-r2)/28);
}
typedef struct {float alarm,comfort,uneasy;} Tone;
static Tone heardTone(const Project *p,int i,int j,float reserve){
    const Beat *b=p->drama.beats+j;
    float memory=recallAt(p,i,j,b->line);
    float question=has(b->line,L"？")||has(b->line,L"?")||has(b->line,L"؟")||has(b->line,L"¿")?1.f:0;
    float sharp=has(b->line,L"！")||has(b->line,L"!")||has(b->line,L"¡")||has(b->line,L"生气")?1.f:0;
    float gentle=has(b->line,L"谢谢")||has(b->line,L"太好")||has(b->line,L"thank")||
        has(b->line,L"merci")||has(b->line,L"gracias")||has(b->line,L"ありがとう")||
        has(b->line,L"감사")||has(b->line,L"спасибо")||has(b->line,L"شكرا")?1.f:0;
    sharp*=1-gentle;
    float uneasy=clamp(memory+.22f*question+.29f*sharp+.41f*unease(b->line)+reserve,0,1);
    return (Tone){sharp,clamp(gentle-memory,0,1),uneasy};
}
// Sample the reason for a hesitation at the end of the question. The
// answer keeps that start time even after the reaction has faded or
// either actor has walked away. Re-evaluate from immutable scene data.
static float replyPause(const Project *p,int i,const Beat *reply,float reserve){
    int role=p->obj[i].id;
    if(!reply||reply->actor!=role||!*reply->line)return 0;
    float amount=0;
    for(int j=p->drama.count-1;j>=0;j--){
        const Beat *b=p->drama.beats+j;
        if(b->last>=reply->first)continue;
        float gap=(float)(reply->first-b->last-1)/p->fps;
        if(gap>=1.05f)break;
        if(b->actor==role||!*b->line)continue;
        int speaker=findObject(p,b->actor);
        if(speaker<0)continue;
        Vec to=stagePose(p,p->obj+i,b->last,NULL).position;
        Vec from=stagePose(p,p->obj+speaker,b->last,NULL).position;
        Vec d=sub(to,from);
        float heard=fade((81-dot(d,d))/20)*(b->target==role?1.f:.67f);
        if(!heard)continue;
        amount+=heard*heardTone(p,i,j,reserve).uneasy*fade(1-gap/1.05f);
    }
    return amount;
}
float microAct(Expression *e,const Project *p,int i,int frame,Pose pose,const Beat *beat,U32 seed){
    int role=p->obj[i].id;
    float hold=0,stress=0,warm=0,breath=0,startle=0;
    float variant=(float)((seed>>5)&255)/255;
    float side=seed&8192?1.f:-1.f;
    float tempo=.88f+.22f*variant;
    const WCHAR *persona=p->profiles[i].persona;
    float reserve=has(persona,L"内向")||has(persona,L"谨慎")||has(persona,L"shy")?.22f:0;
    for(int j=p->drama.count-1;j>=0;j--){
        const Beat *b=p->drama.beats+j;
        if(frame<b->first)continue;
        if(frame-b->last>p->fps*2)break;
        BOOL own=b->actor==role;
        float dt=(float)(frame-b->first)/p->fps;
        float span=(float)(b->last-b->first+1)/p->fps;
        float tail=fade((span+1.15f-dt)/1.15f);
        if(!tail)continue;
        if(own){
            // A private reaction affects only the owner.
            const WCHAR *mood=p->reactions[j].mood;
            float intensity=unease(mood);
            float recoil=has(mood,L"惊")||has(mood,L"surpris")||has(mood,L"驚")||
                has(mood,L"sorpresa")||has(mood,L"удив")?1.f:0;
            stress+=intensity*tail*pulse(dt,.03f,.21f,.17f,.76f);
            startle+=recoil*tail*pulse(dt,.01f,.12f,.05f,.49f);
            // The intake precedes the throat movement. While talking,
            // defer swallowing to the release of the phrase.
            breath+=intensity*tail*pulse(dt,.025f,.27f,.09f,.58f)*.48f;
            float release=*b->line?span:.56f;
            e->swallow+=intensity*tail*pulse(dt,release,.21f,.04f,.32f)*.72f;
            if(!*b->line){
                e->avert+=intensity*tail*pulse(dt,.16f,.15f,.16f,.51f)*.42f;
                e->lidDrop+=intensity*tail*pulse(dt,.20f,.07f,.02f,.13f)*.42f;
            }
            if(b==beat&&*b->line&&(has(p->reactions[j].mood,L"迟疑")||
                has(p->reactions[j].mood,L"犹豫")||has(p->reactions[j].mood,L"hesitat")))
                hold+=.08f+.06f*variant;
            continue;
        }
        int speaker=findObject(p,b->actor);
        if(speaker<0)continue;
        Vec position=stagePose(p,p->obj+speaker,frame,NULL).position;
        float visual=visibleCue(p,i,b,frame,pose,position);
        float directed=b->target==role?1.f:.67f;
        float delay=.12f+.09f*variant;
        float notice=pulse(dt,delay,.16f,.05f,.45f);
        if(b->action==GREET){
            warm+=visual*directed*notice*.85f;
            e->pitch-=visual*directed*pulse(dt,delay+.12f,.16f,0,.30f)*.022f;
        }
        if(b->action==APPROACH||b->action==STAND_UP){
            breath+=visual*notice*.53f;
            e->brow+=visual*notice*.19f;
        }
        if(!*b->line)continue;
        // Follow the existing nine metre hearing rule, independently
        // of line of sight. A spoken concern may come from behind.
        Vec dist=sub(pose.position,position);
        float heard=fade((81-dot(dist,dist))/20)*directed;
        if(!heard)continue;
        Tone tone=heardTone(p,i,j,reserve);
        float t=(dt-delay)*tempo;
        startle+=heard*tone.alarm*pulse(t,0,.10f,.03f,.44f)*.72f;
        warm+=heard*tone.comfort*pulse(t,.08f,.28f,.16f,.62f);
        float weight=heard*tone.uneasy*tail;
        stress+=weight*pulse(t,.05f,.25f,.27f,.69f);
        float alarm=weight*fade((tone.uneasy-.45f)/.29f);
        e->avert+=alarm*pulse(t,.19f,.13f,.28f,.36f);
        e->swallow+=alarm*pulse(t,.56f,.21f,.04f,.31f);
        e->lidDrop+=alarm*pulse(t,.22f,.067f,.012f,.14f);
        breath+=alarm*pulse(t,.03f,.32f,.07f,.64f);
    }
    stress=clamp(stress,0,1);warm=clamp(warm,0,1);
    e->swallow=clamp(e->swallow,0,1);
    e->avert=clamp(e->avert,0,1);
    e->lidDrop=clamp(e->lidDrop,0,.86f);
    if(beat&&beat->actor==role&&*beat->line){
        float dt=(float)(frame-beat->first)/p->fps;
        hold=clamp(hold+.27f*replyPause(p,i,beat,reserve),0,.34f);
        hold=clamp(hold,0,.28f*(beat->last-beat->first)/p->fps);
        breath+=pulse(dt,0,.13f,.03f,.33f)*hold*2.4f;
        e->swallow*=1-fade((dt-hold+.03f)/.12f)*fade(dt/.09f);
    }
    startle=clamp(startle,0,1);
    breath=clamp(breath+.24f*stress+.16f*warm+.54f*startle,0,1);
    e->inhalation=breath*(1-.65f*e->swallow);
    e->pitch+=.016f*startle;
    e->brow+=.19f*startle;
    e->squint-=.12f*startle;
    e->smile+=.24f*warm-.105f*stress;
    e->inner+=.29f*stress;
    e->brow+=.08f*stress+.105f*warm;
    e->squint+=.12f*warm+.08f*stress;
    e->asymmetry+=side*(.055f*stress+.064f*warm);
    e->gazeX=e->gazeX*(1-.77f*e->avert)+side*1.21f*e->avert;
    e->gazeZ=clamp(e->gazeZ-1.52f*e->avert-.28f*stress,-2.1f,2.1f);
    e->pitch+=.009f*e->swallow-.033f*e->avert+.003f*breath;
    e->roll+=side*.014f*stress;
    e->press=.48f*e->swallow+.16f*stress;
    return hold;
}

static BOOL signalTest(Project *p){
    setup(p,0);
    int a=insertObject(p,ACTOR,vec(0,0,0)),b=insertObject(p,ACTOR,vec(.6f,1.3f,0));
    Pose pose=p->obj[a].base,other=p->obj[b].base;
    Beat *cue=p->drama.beats;
    int me=p->obj[a].id,guest=p->obj[b].id;
    *cue=(Beat){guest,me,STAY,0,35,other,other,L"¿Volverás al TÚNEL?"};
    p->drama.count=1;
    if(recalls(L"I was afraid that you would leave",L"Would you like that?")||
       !recalls(L"я боюсь вокзала",L"У ВОКЗАЛА?")||
       !recalls(L"空港が怖い",L"空港へ？")||unease(L"No tengo miedo"))return FALSE;
    Expression rest=expressionAt(p,a,12,pose,cue);
    lstrcpyW(p->drama.roles[a].memory,L"Tengo miedo del túnel");
    Expression fear=expressionAt(p,a,12,pose,cue);
    if(fear.inhalation<=rest.inhalation||fear.avert<=rest.avert)return FALSE;
    Anatomy warm=anatomyAt(&fear,12,24,0),calm=anatomyAt(&rest,12,24,0);
    if(warm.breath<=calm.breath)return FALSE;
    float changed=0;
    for(int k=0;k<36;k++){
        Expression e=expressionAt(p,a,k,pose,cue);
        Anatomy active=anatomyAt(&e,k,24,0),base=anatomyAt(&rest,k,24,0);
        float d=active.pulse-base.pulse;
        changed+=d*d;
        if(active.breath<0||active.breath>1||active.pulse<0||active.pulse>1)return FALSE;
    }
    if(changed<.01f||expressionAt(p,a,12,pose,cue).inhalation!=fear.inhalation)return FALSE;
    p->fps=48;cue->last=71;
    Expression twice=expressionAt(p,a,24,pose,cue);
    if(twice.inhalation!=fear.inhalation||twice.avert!=fear.avert)return FALSE;
    p->fps=24;
    *cue=(Beat){me,guest,STAY,0,35,pose,pose,L""};
    lstrcpyW(p->reactions[0].mood,L"紧张");
    Expression silent=expressionAt(p,a,19,pose,cue);
    lstrcpyW(cue->line,L"Let me finish.");
    Expression speaking=expressionAt(p,a,19,pose,cue);
    Expression released=expressionAt(p,a,41,pose,NULL);
    if(silent.swallow<.5f||speaking.swallow||released.swallow<.4f)return FALSE;
    return TRUE;
}
BOOL responseTest(Project *p){
    if(!signalTest(p))return FALSE;
    setup(p,0);
    int a=insertObject(p,ACTOR,vec(0,0,0)),b=insertObject(p,ACTOR,vec(.6f,1.3f,0));
    Pose pose=p->obj[a].base,other=p->obj[b].base;
    Beat *cue=p->drama.beats;
    int me=p->obj[a].id,guest=p->obj[b].id;
    cue[0]=(Beat){guest,me,STAY,0,35,other,other,L"你还走吗？"};
    cue[1]=(Beat){me,guest,STAY,36,71,pose,pose,L"我想再等一会儿。"};
    p->drama.count=2;
    Expression calm=expressionAt(p,a,15,pose,cue);
    Expression quick=expressionAt(p,a,41,pose,cue+1);
    lstrcpyW(cue->memory,L"还走，我有些害怕");
    lstrcpyW(p->reactions[0].mood,L"紧张");
    lstrcpyW(p->drama.roles[b].memory,L"还走，我有些担心");
    lstrcpyW(cue[1].memory,L"还走，我有些紧张");
    Expression hidden=expressionAt(p,a,15,pose,cue);
    if(hidden.avert||hidden.swallow||calm.gazeZ!=hidden.gazeZ||calm.inner!=hidden.inner)return FALSE;
    lstrcpyW(p->drama.roles[a].memory,L"害怕被问还走吗");
    Expression uneasy=expressionAt(p,a,15,pose,cue);
    Expression swallow=expressionAt(p,a,24,pose,cue);
    Expression late=expressionAt(p,a,41,pose,cue+1);
    // The visual recoil of the speaker has died away before the last
    // vowel. It must not re-time the syllables in mid-reply.
    Expression onset={0},end={0};
    float wait=microAct(&onset,p,a,38,pose,cue+1,11);
    if(wait<.24f||microAct(&end,p,a,68,pose,cue+1,11)!=wait)return FALSE;
    Expression again=expressionAt(p,a,41,pose,cue+1);
    if(again.jaw!=late.jaw||again.press!=late.press||again.lipLead!=late.lipLead)return FALSE;
    if(uneasy.avert<.5f||uneasy.gazeZ>=calm.gazeZ||swallow.swallow<.55f||
       uneasy.inhalation<=calm.inhalation||quick.jaw<=late.jaw)return FALSE;
    p->drama.roles[a].memory[0]=0;
    lstrcpyW(p->prior[a].notes,L"我的记忆「害怕被问还走吗」  ");
    if(expressionAt(p,a,15,pose,cue).avert!=uneasy.avert)return FALSE;
    cue->from.position.y=cue->to.position.y=12;
    if(expressionAt(p,a,15,pose,cue).avert)return FALSE;
    cue->from=cue->to=other;
    cue->action=GREET;
    cue->line[0]=0;
    if(expressionAt(p,a,10,pose,cue).smile<.08f)return FALSE;
    insertObject(p,BOX,vec(.3f,.65f,1));
    return !expressionAt(p,a,10,pose,cue).smile;
}
