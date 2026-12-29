#include "fit.h"
#include "expression.h"
#include "oral.h"
#include "study.h"

#define VERIFY(expr) do{if(!(expr)){logLine(L"FAILED audition " #expr L"\r\n");return 1;}}while(0)
// Service fixtures, never active inside the editor. The optional --casting
// run exercises a genuine, local PNG through the same response parser.
static BOOL has(const WCHAR *s,const WCHAR *part){
    for(;*s;s++){
        int j=0;while(s[j]&&part[j]&&s[j]==part[j])j++;
        if(!part[j])return TRUE;
    }
    return FALSE;
}
static BOOL offer(Rehearsal *job,const WCHAR *req,WCHAR *reply){
    if(has(req,L"保密标记")||has(req,L"不应出现在定妆照"))return FALSE;
    if(job->task==T_DESIGN){
        if(!has(req,L"造船")||!has(req,L"造型模型"))return FALSE;
        lstrcpyW(reply,L"{\"choices\":[{\"message\":{\"content\":\"{\\\"persona\\\":\\\"先观察，表达简练，遇到意外时会反问\\\","
            L"\\\"style\\\":\\\"成年女性，深棕齐肩发，深青色呢外套和象牙色高领衫\\\","
            L"\\\"shape\\\":[168,94,99,96,100,94,1],\\\"colors\\\":[\\\"D3A38A\\\",\\\"32231B\\\",\\\"295660\\\",\\\"283139\\\"]}\"}}]}");
        return TRUE;
    }
    const WCHAR *const angles[]={L"正面定妆照",L"45度斜侧面定妆照",L"90度正侧面定妆照"};
    if((U32)job->photoView>=VIEW_TOTAL||!has(req,angles[job->photoView]))return FALSE;
    if(!has(req,L"齐肩发")||has(req,L"造船")||!has(req,L"图像模型")||!has(req,L"b64_json"))return FALSE;
    lstrcpyW(reply,L"{\"data\":[{\"b64_json\":\"");
    if(!argument(L"--casting")&&!argument(L"--fit")){
        lstrcatW(reply,L"iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAAD0lEQVR4AQEEAPv/ACJBrAGYARBzpnfJAAAAAElFTkSuQmCC");
    }else{
        const WCHAR *const files[]={L"..\\Casting.png",L"..\\Lin-45.png",L"..\\Lin-90.png"};
        HANDLE f=CreateFileW(files[job->photoView],GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        if(f==INVALID_HANDLE_VALUE)return FALSE;
        LARGE_INTEGER size;
        if(!GetFileSizeEx(f,&size)||size.QuadPart<57||size.QuadPart>8*1024*1024){CloseHandle(f);return FALSE;}
        int n=(int)size.LowPart;
        U8 *input=allocate(n);
        BOOL ok=readAll(f,input,n);CloseHandle(f);
        if(!ok){release(input);return FALSE;}
        static const WCHAR alphabet[]=L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        WCHAR *p=reply+lstrlenW(reply);
        for(int i=0;i<n;i+=3){
            U32 a=((U32)input[i]<<16)|(i+1<n?input[i+1]<<8:0)|(i+2<n?input[i+2]:0);
            *p++=alphabet[a>>18];*p++=alphabet[(a>>12)&63];
            *p++=i+1<n?alphabet[(a>>6)&63]:'=';
            *p++=i+2<n?alphabet[a&63]:'=';
        }
        *p=0;release(input);
    }
    lstrcatW(reply,L"\"}]}");
    return TRUE;
}
static BOOL badDesign(Rehearsal *job,const WCHAR *req,WCHAR *reply){
    (void)job;(void)req;
    lstrcpyW(reply,L"{\"choices\":[{\"message\":{\"content\":\"{\\\"style\\\":\\\"错误造型\\\",\\\"shape\\\":[500,1]}\"}}]}");
    return TRUE;
}
// Orbit one textured, articulated performer. Every frame uses the editor
// camera, geometry, lights and depth buffer.
static BOOL turntable(Surface *s,Project *p,int i,const Role *role,const WCHAR *stem){
    p->frames=192;p->obj[i].base.angle=0;
    p->drama.roles[i]=*role;
    int cm=p->profiles[i].shape.height;
    Camera *c=&p->cam[0];
    pictureCamera(c,cm,0,FALSE);
    pictureCamera(&p->cam[1],cm,0,TRUE);
    Vec target=vec(-.009f,.032f,c->eye.z);
    static const int frame[]={0,20,56,72,108,123,179,191};
    static const int angle[]={0,0,45,45,90,90,0,0};
    for(int j=0;j<COUNT(frame)-1;j++){
        int samples=angle[j]==angle[j+1]?1:8;
        for(int b=0;b<samples;b++){
            float t=(float)b/samples;
            int f=frame[j]+(frame[j+1]-frame[j])*b/samples;
            float yaw=angle[j]+(angle[j+1]-angle[j])*t*t*(3-2*t);
            Vec pos=add(target,turn(sub(c->eye,target),-yaw));
            Pose camera={pos,180-yaw,0};
            if(setKey(c->keys,&c->count,f,camera,0)<0)return FALSE;
        }
    }
    WCHAR file[48];
    wsprintfW(file,L"%s.ehp",stem);
    if(!saveProject(file,p))return FALSE;
    if(!argument(L"--casting"))return TRUE;
    static Movie movie;
    wsprintfW(file,L"%s.avi",stem);
    if(!openMovie(&movie,file,p,1280,720))return FALSE;
    for(int f=0;f<p->frames;f++){
        render(s,p,f,0,1280,720);
        if(f==64){
            WCHAR still[48];wsprintfW(still,L"%s.bmp",stem);
            if(!bitmap(still,1280,720,s->pixels))return FALSE;
        }
        if(!appendMovie(&movie,s->pixels))return FALSE;
    }
    return finishMovie(&movie)&&checkMovie(file,1280,720,p->fps,p->frames);
}
// A saved original or a successful guide fit alone is insufficient. Check
// pixels across both eyes, nose and lips at a fixed pose. The contour
// solver now also reads the frontal image, so changing it can move vertices.
static BOOL checkIdentity(Surface *s,Project *p,int i){
    Profile *actor=&p->profiles[i];
    FaceSet *set=&p->faces[i];
    Guides *front=set->guides;
    U64 original=actor->photo;
    U32 image=digest(s->pixels,640*640*4),depth=digest(s->depth,640*640*4);
    if(!front->enabled){
        // The normal offline suite uses a known solid blue PNG. Explicitly
        // accept the template marks, then drop them and verify the fallback.
        front->enabled=TRUE;
        U32 skin=actor->shape.skin;
        actor->shape.skin=0;
        render(s,p,0,0,640,640);
        U32 c=s->pixels[270*640+320];
        if((c&255)<100||(c&255)<(c>>16)*2)return FALSE;
        actor->shape.skin=skin;
        front->enabled=FALSE;
    }else{
        U32 *pixels=allocate(640*640*4);
        memcpy(pixels,s->pixels,640*640*4);
        if(set->oblique&&original!=set->oblique)actor->photo=set->oblique;
        else front->mirror=!front->mirror;
        render(s,p,0,0,640,640);
        int changed=0;
        for(int y=205;y<365;y++)for(int x=259;x<381;x++){
            int j=y*640+x;
            int d=(int)((s->pixels[j]>>8)&255)-(int)((pixels[j]>>8)&255);
            if(d>10||d< -10)changed++;
        }
        release(pixels);
        if(changed<1000)return FALSE;
        if(original!=actor->photo)actor->photo=original;
        else front->mirror=!front->mirror;
        clearTextureCache();
    }
    render(s,p,0,0,640,640);
    return depth==digest(s->depth,640*640*4)&&image==digest(s->pixels,640*640*4);
}
// Offline regression for the dense fit. The five pins stay fixed when a
// ridge is added between landmarks, so fitting only the pins would fail.
static BOOL checkTracing(void){
    Guides g={TRUE,FALSE,{{175,90},{187,112},{180,127},{176,147},{165,156}}};
    U32 *map=allocate(PHOTO_PIXELS*4);
    memset(map,0,PHOTO_PIXELS*4);
    for(int j=0;j<4;j++){
        Mark a=g.point[j],b=g.point[j+1];
        for(int y=a.y;y<=b.y;y++){
            int end=a.x+(b.x-a.x)*(y-a.y)/(b.y-a.y);
            for(int x=100;x<=end;x++)map[y*256+x]=0xc29073;
        }
    }
    ProfileTrace trace;
    BOOL ok=traceProfile(map,&g,&trace)&&trace.rows==66;
    float old=trace.edge[12],mouth=trace.edge[37];
    for(int y=101;y<=103;y++)map[y*256+182]=0xc29073;
    ok=ok&&traceProfile(map,&g,&trace)&&trace.edge[12]>old+.5f&&trace.edge[37]==mouth;
    for(int x=208;x<220;x++)map[118*256+x]=0x886644;
    ok=ok&&!traceProfile(map,&g,&trace)&&!trace.rows;
    release(map);
    return ok;
}
static BOOL checkProfile(Surface *s,Project *p,int i){
    FaceSet *face=&p->faces[i];
    Guides *pins=&face->guides[SIDE_REF];
    const U32 *image=getPhoto(face->side);
    if(!pins->enabled||!image)return TRUE;
    ProfileTrace trace,other;
    if(!traceProfile(image,pins,&trace)){
        logLine(L"Profile uses fallback parameters\r\n");
        return TRUE;
    }
    U32 oldDepth=digest(s->depth,640*640*4);
    int distance=profileError(s,&trace,NULL);
    WCHAR line[96];
    wsprintfW(line,L"Side contour: %d rows, mean horizontal distance %d.%d px at 640x640\r\n",
        trace.rows+1,distance/10,distance%10);
    logLine(line);
    if(distance<0)return FALSE;
    U32 *reverse=allocate(PHOTO_PIXELS*4);
    for(int y=0;y<256;y++)for(int x=0;x<256;x++)reverse[y*256+x]=image[y*256+255-x];
    Guides flipped=*pins;flipped.mirror=!pins->mirror;
    BOOL ok=traceProfile(reverse,&flipped,&other)&&digest(&trace,sizeof trace)==digest(&other,sizeof other);
    memset(reverse,0,PHOTO_PIXELS*4);
    ok=ok&&!traceProfile(reverse,pins,&other)&&!other.rows;
    release(reverse);
    // Moving only the tip pin changes depth even before a colour or
    // coarse nose parameter changes. Restoring it must reproduce the mesh.
    int saved=pins->point[1].x;
    pins->point[1].x+=saved-pins->point[0].x>8?-2:2;
    render(s,p,0,0,640,640);
    ok=ok&&digest(s->depth,640*640*4)!=oldDepth;
    pins->point[1].x=saved;
    render(s,p,0,0,640,640);
    return ok&&digest(s->depth,640*640*4)==oldDepth;
}
static BOOL motionTest(Surface *s,Project *p,int i){
    const Object *o=p->obj+i;
    U32 id=(U32)p->profiles[i].photo;
    float contact=o->appearance?1.194f:2.394f;
    if(blinkAperture(contact,id,o->appearance)!=0||
       blinkAperture(contact-.2f,id,o->appearance)!=1||
       blinkAperture(contact+.2f,id,o->appearance)!=1||
       blinkAperture(contact-.07f,id,o->appearance)<=blinkAperture(contact+.07f,id,o->appearance))return FALSE;
    const Beat *b=p->drama.beats;
    Expression rest=expressionAt(p,i,0,o->base,b);
    Expression a=expressionAt(p,i,14,o->base,b),c=expressionAt(p,i,22,o->base,b);
    if(rest.pitch||rest.roll||rest.gazeX||rest.gazeZ||a.pitch==c.pitch||
       a.gazeZ==c.gazeZ||!(a.pitch*a.pitch+a.roll*a.roll<.01f))return FALSE;
    // Clay inspection must preserve the acting pose, including autonomous gaze.
    const EyePreview clay={0,0,-1,TRUE};
    render(s,p,14,0,640,640);
    U32 depth=digest(s->depth,640*640*4),image=digest(s->pixels,640*640*4);
    renderPortrait(s,p,14,640,&clay);
    if(depth!=digest(s->depth,640*640*4)||image==digest(s->pixels,640*640*4))return FALSE;
    render(s,p,22,0,640,640);
    render(s,p,14,0,640,640);
    if(depth!=digest(s->depth,640*640*4)||image!=digest(s->pixels,640*640*4))return FALSE;
    logLine(L"Blink timing, gaze and moving clay geometry PASS\r\n");
    return TRUE;
}
// Two identical final poses. Only the earlier turn can move the locks.
// This runs on the disposable take after export, with all beats removed.
static BOOL lockTest(Surface *s,Project *p,int i){
    Object *o=p->obj+i;
    if(!o->appearance)return TRUE;
    if(o->count)return FALSE;
    Pose from=o->base;
    from.angle-=50;
    if(setKey(o->keys,&o->count,0,from,0)<0||setKey(o->keys,&o->count,12,o->base,0)<0)return FALSE;
    if(!lockResponseTest(p,i))return FALSE;
    render(s,p,12,0,640,640);
    U32 after=digest(s->depth+640*400,640*142*4);
    o->keys[0].pose=o->base;
    render(s,p,12,0,640,640);
    if(after==digest(s->depth+640*400,640*142*4))return FALSE;
    o->keys[0].pose=from;
    render(s,p,12,0,640,640);
    if(after!=digest(s->depth+640*400,640*142*4))return FALSE;
    logLine(L"Long hair follows prior turn at identical final pose PASS\r\n");
    return TRUE;
}
static BOOL trackingTest(Project *p){
    setup(p,0);
    int a=insertObject(p,ACTOR,vec(0,0,0)),b=insertObject(p,ACTOR,vec(.48f,1.4f,0));
    Pose pose=p->obj[a].base;
    p->obj[b].base.angle=180;
    p->drama.count=1;
    Beat *cue=p->drama.beats;
    *cue=(Beat){p->obj[a].id,p->obj[b].id,STAY,0,47,pose,pose,L"你好"};
    Expression start=expressionAt(p,a,0,pose,cue);
    Expression eyes=expressionAt(p,a,3,pose,cue);
    Expression held=expressionAt(p,a,16,pose,cue);
    Expression listener=expressionAt(p,b,16,p->obj[b].base,cue);
    Expression rest=expressionAt(p,a,70,pose,NULL);
    Expression repeat=expressionAt(p,a,3,pose,cue);
    if(start.focusMeters||eyes.focusMeters<=0||eyes.gazeX<held.gazeX||eyes.yaw<=held.yaw||
        held.yaw>=0||held.focusMeters<1.4f||held.focusMeters>1.6f||listener.focusMeters<=0||
        rest.focusMeters||rest.yaw||eyes.gazeX!=repeat.gazeX||eyes.yaw!=repeat.yaw)return FALSE;
    p->obj[b].base.position.y=4;
    if(expressionAt(p,a,16,pose,cue).focusMeters<4)return FALSE;
    p->obj[b].base.position.y=-1;
    return !expressionAt(p,a,16,pose,cue).focusMeters;
}
// Frame the listener. Play the same cue from opposite sides, off camera.
// Reuse the disposable audition take after its last saved frame.
static BOOL partnerTest(Surface *s,Project *p,int i,const WCHAR *stem){
    Object *o=p->obj+i;
    o->count=0;
    int other=insertObject(p,ACTOR,vec(.54f,1.32f,0));
    if(other<0)return FALSE;
    Object *guest=p->obj+other;
    guest->base.angle=180;
    p->drama.count=1;
    Beat *b=p->drama.beats;
    *b=(Beat){guest->id,o->id,STAY,0,47,guest->base,guest->base,L"看这里。"};
    static const WCHAR *const names[]={L"shift",L"follow",L"reverse"};
    U32 prior=0;
    for(int j=0;j<3;j++){
        if(j==2)guest->base.position.x=b->from.position.x=b->to.position.x=-.54f;
        int frame=j?15:4;
        Expression e=expressionAt(p,i,frame,o->base,b);
        if(e.focusMeters<=0||(j==2?e.yaw<=0:e.yaw>=0))return FALSE;
        render(s,p,frame,0,640,640);
        WCHAR file[48];
        wsprintfW(file,L"%s-%s.bmp",stem,names[j]);
        U32 image=digest(s->pixels+640*190,640*120*4);
        if(image==prior||!bitmap(file,640,640,s->pixels))return FALSE;
        prior=image;
    }
    return TRUE;
}
// Two off-camera partners and one reply. No gaze or head keyframes.
static BOOL focusTake(Surface *s,Project *p,int i,BOOL memory){
    clearBeats(p);
    Object *star=p->obj+i;
    int a=insertObject(p,ACTOR,vec(.54f,1.32f,0));
    int b=insertObject(p,ACTOR,vec(-.48f,1.04f,0));
    if(a<0||b<0)return FALSE;
    lstrcpyW(p->drama.roles[a].name,L"阿远");
    lstrcpyW(p->drama.roles[b].name,L"小禾");
    p->obj[a].base.angle=p->obj[b].base.angle=180;
    p->frames=p->cut=p->night=p->fog=120;
    p->drama.count=3;
    Beat *take=p->drama.beats;
    Object *left=p->obj+a,*right=p->obj+b;
    take[0]=(Beat){left->id,star->id,STAY,0,35,left->base,left->base,L"林夏，船来了。"};
    take[1]=(Beat){right->id,star->id,STAY,36,71,right->base,right->base,L"你还走吗？"};
    take[2]=(Beat){star->id,right->id,STAY,72,107,star->base,star->base,L"我想再等一会儿。"};
    lstrcpyW(p->reactions[2].mood,L"释然");
    const WCHAR *project=memory?L"Lin-memory.ehp":L"Lin-focus.ehp";
    const WCHAR *film=memory?L"Lin-memory.avi":L"Lin-focus.avi";
    p->drama.roles[i].memory[0]=0;
    if(memory)lstrcpyW(p->drama.roles[i].memory,L"上一次没来得及道别，我害怕再听见别人问我还走吗。");
    if(!saveProject(project,p)||!loadProject(project,p))return FALSE;
    Expression reaction=expressionAt(p,i,51,p->obj[i].base,take+1);
    if(memory?(reaction.avert<.5f):(reaction.avert>0))return FALSE;
    render(s,p,51,0,960,540);
    U32 held=digest(s->pixels,960*540*4);
    render(s,p,15,0,960,540);
    if(held==digest(s->pixels,960*540*4))return FALSE;
    clearTextureCache();
    render(s,p,51,0,960,540);
    if(held!=digest(s->pixels,960*540*4))return FALSE;
    if(argument(L"--casting")){
        static Movie clip;
        if(!openMovie(&clip,film,p,960,540))return FALSE;
        for(int j=0;j<p->frames;j++){
            render(s,p,j,0,960,540);
            if(j==51&&held!=digest(s->pixels,960*540*4))return FALSE;
            if(!appendMovie(&clip,s->pixels))return FALSE;
        }
        if(!finishMovie(&clip)||!checkMovie(film,960,540,p->fps,p->frames))return FALSE;
    }
    logLine(L"Two partner turns, spoken reply and focus replay PASS\r\n");
    return TRUE;
}
static int oralExposure(const Surface *s){
    int n=0,sum=0;
    for(int j=0;j<640*640;j++)if(s->depth[j]&&oralSample(s->bounce[j])){
        sum+=(s->pixels[j]>>8)&255;
        n++;
    }
    return n>128?sum*10/n:-1;
}
// Find an open vowel in the actual take. Keep this inspection out of the
// saved project's camera tracks and preserve frame-perfect facial motion.
static BOOL articulationTest(Surface *s,Project *p,int i,const WCHAR *stem){
    int peak=0;
    float gap=0;
    Object *o=&p->obj[i];
    for(int j=0;j<p->frames;j++){
        Expression e=expressionAt(p,i,j,o->base,speakingAt(p,j));
        if(e.jaw>gap){gap=e.jaw;peak=j;}
    }
    if(gap<.5f)return FALSE;
    WCHAR file[64];
    Inspection layers={FACE_MASK,-1,1,0,0,1};
    // The offline comparison shows these exact frames next to the AVI
    // samples. Keep them in head space, without the camera's nod or yaw.
    if(argument(L"--casting")||argument(L"--fit")){
        for(int j=0;j<26;j++){
            int frame=j<13?12+j:146+j-13;
            inspectBody(s,p,i,frame,layers,1280,480);
            wsprintfW(file,L"%s-layers-%d.bmp",stem,frame);
            if(!bitmap(file,1280,480,s->pixels))return FALSE;
        }
    }
    inspectBody(s,p,i,peak,layers,1280,480);
    U32 visible=0;
    for(int k=0;k<1280*480;k++)if(s->depth[k]&&s->ids[k])visible|=PART_BIT(s->ids[k]-1);
    if(visible!=FACE_MASK)return FALSE;
    for(int part=FACE_MUSCLE;part<=FACE_SKIN;part++){
        layers=(Inspection){PART_BIT(part),part,0,24,0,1};
        inspectBody(s,p,i,peak,layers,288,288);
        U32 posed=digest(s->depth,288*288*4);
        inspectBody(s,p,i,0,layers,288,288);
        if(posed==digest(s->depth,288*288*4))return FALSE;
        inspectBody(s,p,i,peak,layers,288,288);
        if(posed!=digest(s->depth,288*288*4))return FALSE;
    }
    logLine(L"Fitted facial layers, cheek motion and reverse seek PASS\r\n");
    Camera *c=p->cam;
    float height=c->eye.z,fov=c->fov;
    c->eye.z-=.021f;c->fov=7.9f;
    render(s,p,peak,0,640,640);
    U32 depth=digest(s->depth,640*640*4);
    wsprintfW(file,L"%s-lips.bmp",stem);
    BOOL ok=bitmap(file,640,640,s->pixels);
    int exposure=oralExposure(s);
    float saved=p->lightAngle;
    p->lightAngle+=110;
    render(s,p,peak,0,640,640);
    p->lightAngle=saved;
    wsprintfW(file,L"%s-lips-light.bmp",stem);
    int relit=oralExposure(s);
    ok=ok&&depth==digest(s->depth,640*640*4)&&exposure>0&&relit>0&&exposure!=relit
        &&bitmap(file,640,640,s->pixels);
    EyePreview clay={0,0,-1,TRUE};
    renderPortrait(s,p,peak,640,&clay);
    wsprintfW(file,L"%s-lips-clay.bmp",stem);
    ok=ok&&depth==digest(s->depth,640*640*4)&&bitmap(file,640,640,s->pixels);
    c->eye.z=height;c->fov=fov;
    wsprintfW(file,L"%s articulation peak at frame %d, oral G x10 %d / %d\r\n",stem,peak,exposure,relit);
    logLine(file);
    return ok;
}
static BOOL expressionTest(Surface *s,Project *p,int i,const Role *role,BOOL second){
    const WCHAR *stem=second?L"Zhou":L"Lin";
    static const WCHAR *const cues[]={L"欣喜",L"疑惑",L"惊讶",L"难过",L"释然"};
    static const WCHAR *const names[]={L"joy",L"doubt",L"surprise",L"sad",L"relief"};
    static const WCHAR *const lines[]={L"你回来啦！",L"码头那边，怎么没灯？",L"什么？船开走了？",L"我还没来得及告别。",L"好，明早一起去接它。"};
    WCHAR file[64];
    p->drama.roles[i]=*role;
    const Object *o=p->obj+i;
    p->frames=48*COUNT(cues);
    p->cut=p->frames;p->night=p->fog=p->frames;
    // Compare the exact same pose, same frame and a closed mouth. A
    // subtitle, changing camera or an idle sway cannot make this pass.
    U32 prior[COUNT(cues)];
    clearBeats(p);
    p->drama.count=1;
    p->drama.beats[0]=(Beat){o->id,0,STAY,0,47,o->base,o->base};
    for(int n=0;n<COUNT(cues);n++){
        lstrcpyW(p->reactions[0].mood,cues[n]);
        render(s,p,18,0,640,640);
        wsprintfW(file,L"%s-%s.bmp",stem,names[n]);
        if(!bitmap(file,640,640,s->pixels))return FALSE;
        prior[n]=digest(s->depth+640*174,640*220*4);
        for(int k=0;k<n;k++)if(prior[k]==prior[n])return FALSE;
    }
    p->drama.count=COUNT(cues);
    for(int j=0;j<COUNT(cues);j++){
        Beat *b=p->drama.beats+j;
        *b=(Beat){o->id,0,STAY,j*48,j*48+47,o->base,o->base};
        lstrcpyW(b->line,lines[j]);
        lstrcpyW(p->reactions[j].mood,cues[j]);
    }
    if(!motionTest(s,p,i))return FALSE;
    if(!articulationTest(s,p,i,stem))return FALSE;
    render(s,p,94,0,640,640);
    U32 image=digest(s->pixels,640*640*4);
    render(s,p,162,0,640,640);
    clearTextureCache();
    render(s,p,94,0,640,640);
    if(image!=digest(s->pixels,640*640*4))return FALSE;
    wsprintfW(file,L"%s-acting.ehp",stem);
    if(!saveProject(file,p))return FALSE;
    if(argument(L"--casting")){
        static Movie movie;
        wsprintfW(file,L"%s-acting.avi",stem);
        if(!openMovie(&movie,file,p,1280,720))return FALSE;
        for(int frame=0;frame<p->frames;frame++){
            render(s,p,frame,0,1280,720);
            if(!appendMovie(&movie,s->pixels))return FALSE;
        }
        if(!finishMovie(&movie)||!checkMovie(file,1280,720,p->fps,p->frames))return FALSE;
    }
    clearBeats(p);
    if(!lockTest(s,p,i))return FALSE;
    if(!partnerTest(s,p,i,stem))return FALSE;
    logLine(L"Five expression shapes and out-of-order replay PASS\r\n");
    return TRUE;
}
static BOOL eyeTest(Surface *s,Project *p,BOOL second){
    const WCHAR *name=second?L"Zhou":L"Lin";
    static const WCHAR *const poses[]={L"left",L"right",L"half",L"closed"};
    static const EyePreview eyes[]={{3.4f,0,1},{-3.4f,0,1},{0,0,.60f},{0,0,0}};
    U32 image=digest(s->pixels,640*640*4),geometry=digest(s->depth,640*640*4);
    U32 frames[COUNT(eyes)],depth[COUNT(eyes)];
    for(int j=0;j<COUNT(eyes);j++){
        WCHAR file[48];
        renderPortrait(s,p,0,640,eyes+j);
        wsprintfW(file,L"%s-%s.bmp",name,poses[j]);
        if(!bitmap(file,640,640,s->pixels))return FALSE;
        frames[j]=digest(s->pixels+640*190,640*80*4);
        depth[j]=digest(s->depth+640*190,640*80*4);
    }
    // Blinks must change the geometry. A low-contrast proof may not
    // provide usable irises, in which case gaze remains at rest.
    if(frames[2]==frames[3]||depth[2]==depth[3])return FALSE;
    if(frames[0]!=frames[1]&&depth[0]==depth[1])return FALSE;
    float savedLight=p->lightAngle;
    for(int j=1;j<=2;j++){
        WCHAR file[48];
        p->lightAngle=savedLight+90.f*j;
        render(s,p,0,0,640,640);
        wsprintfW(file,L"%s-light%d.bmp",name,90*j);
        if(!bitmap(file,640,640,s->pixels)||geometry!=digest(s->depth,640*640*4)||
            image==digest(s->pixels,640*640*4))return FALSE;
    }
    p->lightAngle=savedLight;
    render(s,p,0,0,640,640);
    if(image!=digest(s->pixels,640*640*4)||geometry!=digest(s->depth,640*640*4))return FALSE;
    logLine(frames[0]!=frames[1]?L"Gaze, partial and closed eyelids, reset PASS\r\n":
        L"Iris fallback, partial and closed eyelids, reset PASS\r\n");
    return TRUE;
}
static BOOL shootTest(Surface *s,const Project *p,int index){
    Project *shot=allocate(sizeof *shot);
    setup(shot,0);
    int i=insertObject(shot,ACTOR,vec(0,0,0));
    shot->obj[i].appearance=p->obj[index].appearance;
    shot->obj[i].color=p->obj[index].color;
    shot->profiles[i]=p->profiles[index];
    shot->faces[i]=p->faces[index];
    Camera *c=shot->cam;
    int cm=shot->profiles[i].shape.height;
    BOOL second=index==1;
    pictureCamera(c,cm,0,FALSE);
    render(s,shot,0,0,640,640);
    if(shot->faces[i].guides[FRONT_REF].enabled&&!checkCervical(0,TRUE)){release(shot);return FALSE;}
    U32 before=digest(s->depth,640*640*4);
    WCHAR report[128];
    wsprintfW(report,L"Face rows: %d / %d / %d, estimated oblique yaw %d\r\n",
        s->fitRows[0],s->fitRows[1],s->fitRows[2],s->fitYaw);
    logLine(report);
    wsprintfW(report,L"Accepted depth patches: oblique %d, side %d\r\n",s->matched[0],s->matched[1]);
    logLine(report);
    BOOL ok=bitmap(second?L"Zhou-front.bmp":L"Casting-front.bmp",640,640,s->pixels);
    if(argument(L"--fit")||argument(L"--casting")){
        U32 appearance=digest(s->pixels,640*640*4);
        const EyePreview clay={0,0,-1,TRUE};
        renderPortrait(s,shot,0,640,&clay);
        ok=ok&&before==digest(s->depth,640*640*4)&&appearance!=digest(s->pixels,640*640*4);
        ok=ok&&bitmap(second?L"Zhou-clay.bmp":L"Lin-clay.bmp",640,640,s->pixels);
        render(s,shot,0,0,640,640);
        ok=ok&&appearance==digest(s->pixels,640*640*4);
    }
    if(!checkIdentity(s,shot,i)){release(shot);return FALSE;}
    if(argument(L"--fit")||argument(L"--casting"))ok=ok&&eyeTest(s,shot,second);
    logLine(L"Rendered portrait binding, cache reset and frame reproduction PASS\r\n");
    Shape original=shot->profiles[i].shape;
    shot->profiles[i].shape.jaw=original.jaw>100?85:115;
    render(s,shot,0,0,640,640);
    ok=ok&&before!=digest(s->depth,640*640*4);
    shot->profiles[i].shape=original;
    shot->obj[i].base.angle=45;pictureCamera(c,cm,45,FALSE);
    render(s,shot,0,0,640,640);
    ok=ok&&bitmap(second?L"Zhou-45.bmp":L"Casting-45.bmp",640,640,s->pixels);
    int yaw=s->fitYaw;
    if(yaw){
        U32 joint=digest(s->depth,640*640*4);
        Guides *g=&shot->faces[i].guides[OBLIQUE_REF];
        g->enabled=FALSE;
        render(s,shot,0,0,640,640);
        ok=ok&&!s->fitYaw&&joint!=digest(s->depth,640*640*4);
        g->enabled=TRUE;
        render(s,shot,0,0,640,640);
        ok=ok&&joint==digest(s->depth,640*640*4);
        shot->obj[i].base.angle=(float)yaw;pictureCamera(c,cm,yaw,FALSE);
        render(s,shot,0,0,640,640);
        ok=ok&&bitmap(second?L"Zhou-match.bmp":L"Lin-match.bmp",640,640,s->pixels);
        logLine(L"Oblique constraint removal and restoration PASS\r\n");
    }
    shot->obj[i].base.angle=90;pictureCamera(c,cm,90,FALSE);
    render(s,shot,0,0,640,640);
    ok=ok&&bitmap(second?L"Zhou-side.bmp":L"Casting-side.bmp",640,640,s->pixels);
    ok=ok&&checkProfile(s,shot,i);
    if(argument(L"--fit")||argument(L"--casting")){
        const int angles[]={15,30,60,75,116,165,-45};
        for(int n=0;n<COUNT(angles);n++){
            WCHAR file[48];
            wsprintfW(file,second?L"Zhou-angle-%d.bmp":L"Angle-%d.bmp",angles[n]);
            shot->obj[i].base.angle=(float)angles[n];pictureCamera(c,cm,angles[n],FALSE);
            render(s,shot,0,0,512,512);
            ok=ok&&bitmap(file,512,512,s->pixels);
        }
        shot->obj[i].base.angle=0;pictureCamera(c,cm,0,FALSE);
        render(s,shot,shot->obj[i].appearance?29:57,0,640,640);
        ok=ok&&bitmap(second?L"Zhou-blink.bmp":L"Blink.bmp",640,640,s->pixels);
        shot->drama.count=1;
        shot->drama.beats[0]=(Beat){shot->obj[i].id,0,STAY,0,48,shot->obj[i].base,shot->obj[i].base,L"试镜"};
        render(s,shot,9,0,640,640);
        ok=ok&&bitmap(second?L"Zhou-talk.bmp":L"Talk.bmp",640,640,s->pixels);
        clearBeats(shot);
        Project *take=allocate(sizeof *take);
        *take=*shot;
        ok=ok&&expressionTest(s,take,i,&p->drama.roles[index],second);
        for(int memory=0;!second&&memory<2;memory++){
            *take=*shot;
            take->drama.roles[i]=p->drama.roles[index];
            ok=ok&&focusTake(s,take,i,memory);
        }
        release(take);
    }
    ok=ok&&turntable(s,shot,i,&p->drama.roles[index],second?L"Zhou":L"Turntable");
    release(shot);return ok;
}
// Exercise migration without external test data. The layout of every legacy
// prefix is asserted in core.h, including padding between consecutive shots.
static BOOL legacyFormat(const Project *p,Project *copy,int version){
    U32 size=version==6?SIXTH_PROJECT_BYTES:version==5?FIFTH_PROJECT_BYTES:version==4?FOURTH_PROJECT_BYTES:
        version==3?THIRD_PROJECT_BYTES:version==2?SECOND_PROJECT_BYTES:LEGACY_PROJECT_BYTES;
    WCHAR name[40];
    BOOL ok=TRUE;
    for(int multi=0;multi<=1;multi++){
        wsprintfW(name,L"Legacy%d-%d.ehp",version,multi);
        U32 bytes=multi?FIELD_OFFSET(Book,shots)+SHOTS*size:size;
        U8 *raw=allocate(bytes);
        if(multi){
            int *head=(int *)raw;
            head[0]=2;head[1]=0;head[2]=head[3]=1;
        }
        U8 *shot=raw+(multi?FIELD_OFFSET(Book,shots):0);
        if(version<3)memcpy(shot,p,size);
        else{
            memcpy(shot,p,SECOND_PROJECT_BYTES);
            int width=version==6?448:128;
            for(int j=0;j<BEATS;j++){
                U8 *route=shot+SECOND_PROJECT_BYTES+width*j;
                memcpy(route,p->routes+j,width-4);
                memcpy(route+width-4,&p->routes[j].cushion,4);
            }
            U32 start=SECOND_PROJECT_BYTES+width*BEATS;
            memcpy(shot+start,(const U8 *)p+FIELD_OFFSET(Project,prior),size-start);
            if(version>=4)memset(shot+start+sizeof p->prior+FIELD_OFFSET(Profile,physique),0xff,4);
        }
        if(multi)memcpy(shot+size,shot,size);
        U32 header[]={((0x30u+version)<<24)|(multi?0x424845u:0x504845u),1,bytes,digest(raw,bytes)};
        HANDLE f=CreateFileW(name,GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
        if(f==INVALID_HANDLE_VALUE){release(raw);return FALSE;}
        ok=writeAll(f,header,sizeof header)&&writeAll(f,raw,bytes);
        if(version>=4&&p->profiles[2].photo){
            // EHP4 has only the frontal view. EHP5/6 store every distinct
            // reference once, even when both shots reuse the same actor.
            U64 seen[VIEW_TOTAL]={0};
            for(int v=0;ok&&v<(version==4?1:VIEW_TOTAL);v++){
                U64 id=referenceId(p,2,v);
                if(!id)continue;
                int j=0;
                while(j<v&&seen[j]!=id)j++;
                if(j<v)continue;
                seen[v]=id;
                int length;const U8 *png=getOriginal(id,&length);
                ok=png&&writeAll(f,&length,sizeof length)&&writeAll(f,png,length);
            }
        }
        CloseHandle(f);release(raw);
        if(version>=4)clearPhotoCache();
        if(multi){
            Book *book=allocate(sizeof *book);
            ok=ok&&loadBook(name,book)&&book->count==2;
            *copy=book->shots[1];release(book);
        }else ok=ok&&loadProject(name,copy);
        U32 compare=version==6?sizeof *p:size+(version>=3?ROUTE_GROWTH:0);
        if(!ok||digest(p,compare)!=digest(copy,compare)||copy->profiles[1].photo||!validProject(copy))return FALSE;
        if(version>=5)for(int v=0;v<VIEW_TOTAL;v++){
            U64 id=referenceId(p,2,v);
            if(referenceId(copy,2,v)!=id||(id&&!getPhoto(id)))return FALSE;
        }
    }
    return TRUE;
}
static BOOL openScene(Rehearsal *job,const WCHAR *req,WCHAR *reply){
    // Reorder the replies explicitly, including one character using the
    // same provider as another. Check that the private agenda stays private.
    static const int speaker[]={1,2,1,3,2,3,1,2};
    static const WCHAR *const lines[]={
        L"明早，老地方等你？",L"你还没去过码头吧？",L"季师傅，船还在原位吗？",
        L"不在了。昨晚我把它开走了。",L"你把船卖了？",L"送修。你们猜是谁付的钱？",
        L"是我。想给你个惊喜。",L"那明早换我来掌舵。"};
    int k=job->completed,index=speaker[k];
    if(job->current!=index||has(req,L"已付定金")!=(index==1)||
        lstrcmpW(job->provider.model,index==2?L"乙":L"甲"))return FALSE;
    int next=k==7?0:speaker[k+1]+1;
    const WCHAR *action=k<2?L"sit":k==3?L"greet":k==7?L"stand":L"wait";
    wsprintfW(reply,L"{\"choices\":[{\"message\":{\"content\":\"{\\\"action\\\":\\\"%s\\\",\\\"target\\\":%d,"
        L"\\\"line\\\":\\\"%s\\\",\\\"memory\\\":\\\"%s\\\",\\\"mood\\\":\\\"%s\\\",\\\"goal\\\":\\\"%s\\\",\\\"next\\\":%d}\"}}]}",
        action,k<2?-4-k:0,lines[k],lines[k],k<5?L"试探":L"释然",k==7?L"明早准备掌舵":L"",next);
    return TRUE;
}
static BOOL auditionEnsemble(Surface *s,const Project *src){
    static Rehearsal job;
    static Provider models[CHANNELS]={{L"",L"甲"},{L"",L"乙"}};
    job.project=*src;
    Project *p=&job.project;clearBeats(p);
    int guest=insertObject(p,ACTOR,vec(-2.65f,-.135f,.093f));
    if(guest!=3)return FALSE;
    p->obj[guest].base.angle=167;p->obj[guest].color=0x58684c;p->obj[guest].appearance=0;
    p->cam[0].fov=47;p->cam[1]=p->cam[0];p->cam[1].eye=vec(1.56f,-1.65f,1.27f);
    p->cam[1].pitch=-7;p->cam[1].yaw=91;
    lstrcpyW(p->drama.direction,L"两兄妹在咖啡馆重逢，季师傅正好经过。");
    lstrcpyW(p->profiles[1].privateFacts,L"修船已付定金。");
    lstrcpyW(p->drama.roles[3].name,L"季师傅");
    lstrcpyW(p->drama.roles[3].identity,L"老船长，说话喜欢留个悬念");
    lstrcpyW(p->drama.roles[3].memory,L"我昨晚把老船开去船厂了。");
    lstrcpyW(p->drama.roles[3].goal,L"弄清楚他们明天是否来取船");
    p->profiles[3].shape=(Shape){184,114,106,115,94,115,0xba815e,0x776c60,0x473631};
    job.channels=models;job.open=TRUE;job.index=1;job.rounds=8;
    if(!saveProject(L"OpenCast-stage.ehp",p)||!rehearse(&job,openScene))return FALSE;
    if(lstrcmpW(currentGoal(p,2,p->frames),L"明早准备掌舵"))return FALSE;
    if(argument(L"--casting")){
        static Movie movie;
        if(!openMovie(&movie,L"OpenCast.avi",p,1280,720))return FALSE;
        for(int frame=0;frame<p->frames;frame++){
            render(s,p,frame,frame>=p->cut,1280,720);
            if(!appendMovie(&movie,s->pixels))return FALSE;
        }
        if(!finishMovie(&movie)||!checkMovie(L"OpenCast.avi",1280,720,p->fps,p->frames))return FALSE;
    }
    render(s,p,167,1,1280,720);
    if(!bitmap(L"OpenCast.bmp",1280,720,s->pixels)||!saveProject(L"OpenCast.ehp",p))return FALSE;
    U32 still=digest(s->pixels,1280*720*4);
    clearPhotoCache();
    memset(p,0,sizeof *p);
    if(!loadProject(L"OpenCast.ehp",p)||p->drama.count!=8||!getPhoto(p->profiles[2].photo))return FALSE;
    render(s,p,167,1,1280,720);
    return still==digest(s->pixels,1280*720*4);
}
// A second, closer angle in the two-person scene. Follow the scripted
// stand-up with editable camera keys so the face stays visible in motion.
static BOOL closeShot(Project *p,int i){
    Camera *c=p->cam+1;
    c->fov=25;c->yaw=-30;c->pitch=-3;c->count=0;
    int frames[]={96,142,148,152,156,160,164,170,178,184,191};
    for(int j=0;j<COUNT(frames);j++){
        int f=frames[j];
        Pose actor=stagePose(p,p->obj+i,f,NULL);
        float seated=sittingAt(p,p->obj[i].id,f,NULL);
        Vec target=add(actor.position,vec(.009f,-.032f-.042f*seated,1.512f-.354f*seated));
        Vec position=add(target,turn(vec(0,-1.095f,.051f),c->yaw));
        if(!j)c->eye=position;
        if(setKey(c->keys,&c->count,f,(Pose){position,c->yaw,c->pitch},0)<0)return FALSE;
    }
    return TRUE;
}
int auditionTest(Surface *s){
    VERIFY(muscleTest()&&oralTest()&&tissueTest());
    logLine(L"Actor-specific hinge, muscle origins and cheek fat transport PASS\r\n");
    logLine(L"Cheek patch compression, stretch, rigid motion and degeneration PASS\r\n");
    VERIFY(globeTest());
    logLine(L"Corneal depth and occlusion by closed lids PASS\r\n");
    logLine(L"Paired facial pulls, lip seal, dental hinge and tongue targets PASS\r\n");
    VERIFY(reliefTest());
    VERIFY(exposureTest());
    VERIFY(skinTransportTest());
    logLine(L"Diffuse skin transport, flat field and material boundaries PASS\r\n");
    logLine(L"Low-frequency illumination gradient and fallback PASS\r\n");
    logLine(L"Depth parallax, exposure invariance and flat rejection PASS\r\n");
    static Rehearsal job;
    static Project again;
    Project *p=&job.project;
    VERIFY(trackingTest(p));
    VERIFY(responseTest(p));
    logLine(L"Personal recall, hesitation, swallowing and unseen or private cues PASS\r\n");
    logLine(L"Paired fixation, neck lag, disengagement and replay PASS\r\n");
    BOOL real=argument(L"--casting")||argument(L"--fit");
    VERIFY(checkTracing());
    logLine(L"Between-pin detail and background rejection PASS\r\n");
    setup(p,1);
    for(int v=1;v<=3;v++)VERIFY(legacyFormat(p,&again,v));
    logLine(L"Legacy EHP/EHB 1-3 import PASS\r\n");
    VERIFY(loadProject(L"Cafe.ehp",p));
    job.index=2;job.task=T_DESIGN;
    Profile *a=&p->profiles[job.index];
    a->acting=1;a->design=3;a->image=CHANNELS-1;
    lstrcpyW(p->world,L"老港边的造船厂刚停工。");
    lstrcpyW(a->publicFacts,L"在海港经营咖啡馆，擅长修理老物件");
    lstrcpyW(a->privateFacts,L"保密标记");
    lstrcpyW(p->drama.roles[2].memory,L"不应出现在定妆照");
    lstrcpyW(job.provider.model,L"造型模型");
    a->locks=LOCK_SHAPE|LOCK_PERSONA;
    a->shape.face=113;lstrcpyW(a->persona,L"谨慎");
    VERIFY(designRole(&job,offer)&&a->shape.face==113&&!lstrcmpW(a->persona,L"谨慎"));
    a->locks=0;
    VERIFY(designRole(&job,offer)&&a->shape.height==168&&a->shape.face==99&&p->obj[2].color==0x295660);
    U32 stamp=digest(p,sizeof *p);
    VERIFY(!designRole(&job,badDesign)&&digest(p,sizeof *p)==stamp);
    job.error[0]=0;job.task=T_PHOTO;
    job.provider.explicitBase64=TRUE;lstrcpyW(job.provider.model,L"图像模型");
    VERIFY(generatePhoto(&job,offer)&&a->photo!=0);
    int bytes;
    const U8 *original=getOriginal(a->photo,&bytes);
    VERIFY(original&&bytes>57);
    U8 *png=allocate(bytes);memcpy(png,original,bytes);
    U32 *temp=allocate(PHOTO_PIXELS*4);
    VERIFY(!decodePortrait(png,bytes-1,temp));
    png[32]^=1;
    VERIFY(!decodePortrait(png,bytes,temp));
    release(temp);release(png);
    if(real){
        VERIFY(job.fitted&&fitPhoto(p,2));
        for(int view=0;view<VIEW_TOTAL;view++){
            if(view){
                const WCHAR *path=view==SIDE_REF?L"..\\Lin-90.png":L"..\\Lin-45.png";
                if(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES)continue;
                job.photoView=view;
                U64 front=a->photo;
                VERIFY(generatePhoto(&job,offer)&&job.fitted&&front==a->photo);
                VERIFY(referenceId(p,2,view)==readReference(path));
            }
            WCHAR values[300]={0};
            for(int k=0;k<guideCount(view);k++){
                Mark q=p->faces[2].guides[view].point[k];
                wsprintfW(values+lstrlenW(values),L"%d,%d ",q.x,q.y);
            }
            logLine(values);logLine(L"\r\n");
        }
        Features *f=&p->faces[2].features;
        WCHAR dims[220];
        wsprintfW(dims,L"eye %d aperture %d brow %d nose %d wing %d lip %d width %d thickness %d depth %d chin %d cheek %d\r\n",
           f->eyeZ,f->lid,f->brow,f->noseZ,f->wing,f->lipZ,f->mouth,f->lip,a->shape.nose,f->chinOffset,f->cheekOffset);
        logLine(dims);
        WCHAR report[200];
        wsprintfW(report,L"Portrait fit: face %d jaw %d eyes %d skin %06X hair %06X jacket %06X\r\n",
            a->shape.face,a->shape.jaw,a->shape.eyes,a->shape.skin,a->shape.hair,p->obj[2].color);
        logLine(report);
    }else{
        VERIFY(getPhoto(a->photo)[0]==0x2241ac&&!fitPhoto(p,2));
        for(int view=OBLIQUE_REF;view<VIEW_TOTAL;view++){
            job.photoView=view;
            VERIFY(generatePhoto(&job,offer)&&!job.fitted&&referenceId(p,2,view)==a->photo);
        }
    }
    lstrcpyW(a->privateFacts,L"老渡船的钥匙一直在我这里。");
    lstrcpyW(p->drama.roles[2].memory,L"哥哥临行前，把船钥匙交给了我。");
    U32 pngHash=digest(original,bytes);
    VERIFY(legacyFormat(p,&again,4)&&getPhoto(again.profiles[2].photo));
    for(int j=OBLIQUE_REF;j<VIEW_TOTAL;j++){
        // The cold v4 import restores the front only. Reopen these through
        // the same PNG reader as a new user-supplied reference.
        U64 id=referenceId(p,2,j);
        if(id&&id!=a->photo)VERIFY(id==readReference(j==SIDE_REF?L"..\\Lin-90.png":L"..\\Lin-45.png"));
    }
    VERIFY(legacyFormat(p,&again,5)&&getPhoto(again.profiles[2].photo));
    VERIFY(legacyFormat(p,&again,6)&&getPhoto(again.profiles[2].photo));
    VERIFY(again.faces[2].guides[FRONT_REF].enabled==real);
    logLine(L"Legacy EHP/EHB 4 to 6 with embedded portraits PASS\r\n");
    BOOL pair=real&&GetFileAttributesW(L"..\\Zhou.png")!=INVALID_FILE_ATTRIBUTES;
    if(pair){
        Profile *other=&p->profiles[1];
        p->obj[1].appearance=0;
        other->shape.height=180;other->shape.build=104;
        lstrcpyW(other->style,L"短发，铁锈色夹克，深色高领衫");
        VERIFY(assignReference(p,1,FRONT_REF,readReference(L"..\\Zhou.png")));
        if(GetFileAttributesW(L"..\\Zhou-90.png")!=INVALID_FILE_ATTRIBUTES)
            VERIFY(assignReference(p,1,SIDE_REF,readReference(L"..\\Zhou-90.png")));
        VERIFY(other->photo!=a->photo);
        for(int v=0;v<VIEW_TOTAL;v++)if(referenceId(p,1,v)){
            WCHAR values[240]={0};
            for(int k=0;k<guideCount(v);k++){
                Mark q=p->faces[1].guides[v].point[k];
                wsprintfW(values+lstrlenW(values),L"%d,%d ",q.x,q.y);
            }
            logLine(values);logLine(L"\r\n");
        }
    }
    VERIFY(closeShot(p,2));
    VERIFY(saveProject(L"Casting.ehp",p));
    clearPhotoCache();
    VERIFY(loadProject(L"Casting.ehp",&again));
    int restored=0;
    original=getOriginal(again.profiles[2].photo,&restored);
    VERIFY(original&&restored==bytes&&digest(original,restored)==pngHash);
    VERIFY(digest(p,sizeof *p)==digest(&again,sizeof again)&&getPhoto(again.profiles[2].photo));
    Book *book=allocate(sizeof *book);
    book->count=2;book->episode[0]=book->episode[1]=1;
    book->shots[0]=again;VERIFY(continueShot(&again,&book->shots[1]));
    VERIFY(saveBook(L"Proofs.ehp",book));
    clearPhotoCache();
    VERIFY(loadBook(L"Proofs.ehp",book));
    VERIFY(book->shots[1].profiles[2].photo==a->photo);
    VERIFY(digest(&book->shots[1].faces[2],sizeof(FaceSet))==digest(&p->faces[2],sizeof(FaceSet)));
    release(book);
    again=*p;
    removeObject(&again,1);
    VERIFY(again.profiles[1].photo==a->photo&&digest(&again.faces[1],sizeof(FaceSet))==digest(&p->faces[2],sizeof(FaceSet))&&validProject(&again));
    again.faces[1].guides[0].point[1].x=999;VERIFY(!validProject(&again));
    again=*p;
    again.profiles[2].locks=LOCK_SHAPE|LOCK_COLORS;
    U32 shapeCheck=digest(&again.profiles[2].shape,sizeof(Shape));
    VERIFY(!applyGuides(&again,2,FRONT_REF)&&shapeCheck==digest(&again.profiles[2].shape,sizeof(Shape)));

    again=*p;
    for(int view=0;view<VIEW_TOTAL;view++){
        U64 id=referenceId(p,2,view);
        if(!id)continue;
        Guides *g=&again.faces[2].guides[view];
        if(!g->enabled)g->enabled=TRUE;
        VERIFY(guidesPlausible(g,view)&&applyGuides(&again,2,view));
        WCHAR path[32];wsprintfW(path,L"Proof-%d.png",view);
        VERIFY(exportReference(path,id)&&readReference(path)==id&&!exportReference(path,id));
        if(view==SIDE_REF){
            int nose=again.profiles[2].shape.nose;
            g->point[1].x+=nose>=100?-2:2;
            VERIFY(applyGuides(&again,2,view)&&again.profiles[2].shape.nose!=nose);
        }else if(view==OBLIQUE_REF){
            int cheek=again.faces[2].features.cheekOffset;
            g->point[3].x=g->point[1].x+(cheek>0?1:15);
            VERIFY(applyGuides(&again,2,view)&&again.faces[2].features.cheekOffset!=cheek);
            g->point[3].x=g->point[1].x+28;
            VERIFY(applyGuides(&again,2,view)&&again.faces[2].features.cheekOffset==4);
            g->point[3].x=g->point[1].x-2;
            VERIFY(applyGuides(&again,2,view)&&again.faces[2].features.cheekOffset==-4);
        }else{
            int width=again.faces[2].features.mouth;
            g->point[9].x+=width>25?4:-4;
            VERIFY(applyGuides(&again,2,view)&&again.faces[2].features.mouth!=width);
        }
    }
    logLine(L"Multi-angle routing, landmark edits, export originals and role removal PASS\r\n");
    VERIFY(shootTest(s,p,2));
    if(pair)VERIFY(shootTest(s,p,1));
    VERIFY(auditionEnsemble(s,p));
    if(real){
        int frames[]={110,156,182};
        for(int j=0;j<COUNT(frames);j++){
            render(s,p,frames[j],1,1280,720);
            WCHAR name[40];
            wsprintfW(name,L"Cafe-look-%d.bmp",frames[j]);
            VERIFY(bitmap(name,1280,720,s->pixels));
        }
    }
    HANDLE file=CreateFileW(L"Broken-photo.ehp",GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
    VERIFY(file!=INVALID_HANDLE_VALUE);
    U32 header[]={0x37504845,1,sizeof *p,digest(p,sizeof *p)};
    VERIFY(writeAll(file,header,sizeof header)&&writeAll(file,p,sizeof *p));
    CloseHandle(file);
    VERIFY(!loadProject(L"Broken-photo.ehp",&again)&&validProject(&again));
    if(argument(L"--casting")){
        static Movie movie;
        VERIFY(openMovie(&movie,L"Casting.avi",p,1280,720));
        for(int frame=0;frame<p->frames;frame++){
            render(s,p,frame,frame>=p->cut,1280,720);
            if(frame==110)VERIFY(bitmap(L"Casting-cafe.bmp",1280,720,s->pixels));
            VERIFY(appendMovie(&movie,s->pixels));
        }
        VERIFY(finishMovie(&movie)&&checkMovie(L"Casting.avi",1280,720,p->fps,p->frames));
    }
    logLine(L"Design locks, PNG, calibration, moving mesh, EHP1-7 and EHB1-7 PASS\r\n");
    return 0;
}
