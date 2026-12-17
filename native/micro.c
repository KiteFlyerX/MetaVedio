#include "expression.h"
#include "drama.h"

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
static WCHAR fold(WCHAR c){return c>=L'A'&&c<=L'Z'?(WCHAR)(c+32):c;}
static BOOL has(const WCHAR *s,const WCHAR *word){
    for(;*s;s++){
        int j=0;
        while(word[j]&&fold(s[j])==word[j])j++;
        if(!word[j])return TRUE;
    }
    return FALSE;
}
static float unease(const WCHAR *s){
    if(has(s,L"担心")||has(s,L"害怕")||has(s,L"失去")||has(s,L"愧疚")||
       has(s,L"紧张")||has(s,L"不安")||has(s,L"后悔")||has(s,L"犹豫")||
       has(s,L"迟疑")||has(s,L"难过")||has(s,L"afraid")||has(s,L"nervous")||
       has(s,L"anxious")||has(s,L"hesitat"))return 1;
    return 0;
}
static BOOL han(WCHAR c){return c>=0x4e00&&c<=0x9fff;}
static BOOL letter(WCHAR c){c=fold(c);return c>='a'&&c<='z';}
// Interpret a shared pair of Han characters or a whole Latin word as
// a possible reminder. No transcription of the memory goes into a cue.
static BOOL recalls(const WCHAR *s,const WCHAR *line){
    if(!*s)return FALSE;
    for(int j=0;line[j];j++){
        int n=0;
        if(han(line[j])&&han(line[j+1])){
            if(line[j]==L'我'||line[j]==L'你'||line[j]==L'的'||line[j+1]==L'了')continue;
            n=2;
        }else if(letter(line[j])&&(!j||!letter(line[j-1]))){
            while(letter(line[j+n]))n++;
            if(n<4)continue;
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
float microAct(Expression *e,const Project *p,int i,int frame,Pose pose,const Beat *beat,U32 seed){
    int role=p->obj[i].id;
    float hold=0,stress=0,warm=0,answer=0,breath=0;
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
            float intensity=unease(p->reactions[j].mood);
            stress+=intensity*tail*pulse(dt,.03f,.21f,.17f,.76f);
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
        if(b->action==GREET)warm+=visual*directed*notice*.85f;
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
        float memory=recallAt(p,i,j,b->line);
        float question=has(b->line,L"？")||has(b->line,L"?")?1.f:0;
        float sharp=has(b->line,L"！")||has(b->line,L"!")||has(b->line,L"生气")?1.f:0;
        float gentle=has(b->line,L"谢谢")||has(b->line,L"太好")||has(b->line,L"thank")?1.f:0;
        float uneasy=clamp(memory+.22f*question+.29f*sharp+.41f*unease(b->line)+reserve,0,1);
        float t=(dt-delay)*tempo;
        warm+=heard*clamp(gentle-memory,0,1)*pulse(t,.08f,.28f,.16f,.62f);
        float weight=heard*uneasy*tail;
        stress+=weight*pulse(t,.05f,.25f,.27f,.69f);
        if(uneasy>.48f){
            e->avert+=weight*pulse(t,.19f,.13f,.28f,.36f);
            e->swallow+=weight*pulse(t,.56f,.21f,.04f,.31f);
            e->lidDrop+=weight*pulse(t,.22f,.067f,.012f,.14f);
            breath+=weight*pulse(t,.03f,.32f,.07f,.64f);
        }
        if(beat&&beat->actor==role&&beat->first>b->last&&*beat->line){
            float gap=(float)(beat->first-b->last-1)/p->fps;
            answer+=heard*uneasy*fade(1-gap/1.05f);
        }
    }
    stress=clamp(stress,0,1);warm=clamp(warm,0,1);
    e->swallow=clamp(e->swallow,0,1);
    e->avert=clamp(e->avert,0,1);
    e->lidDrop=clamp(e->lidDrop,0,.86f);
    if(beat&&beat->actor==role&&*beat->line){
        float dt=(float)(frame-beat->first)/p->fps;
        hold=clamp(hold+.27f*answer,0,.34f);
        hold=clamp(hold,0,.28f*(beat->last-beat->first)/p->fps);
        breath+=pulse(dt,0,.13f,.03f,.33f)*hold*2.4f;
        e->swallow*=1-fade((dt-hold+.06f)/.12f);
    }
    e->inhalation=clamp(breath+.24f*stress+.09f*warm,0,1);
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

BOOL responseTest(Project *p){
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
