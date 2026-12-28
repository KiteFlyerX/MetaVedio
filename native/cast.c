#include "ui.h"
#include "fit.h"

// Draw system glyphs into a small coverage mask, then composite in software.
// Both the offscreen video path and the interactive viewport use this function.
void drawDialogue(Surface *s,const Project *p,int frame){
    const Beat *beat=speakingAt(p,frame);
    if(!beat||!*beat->line)return;
    int idx=findObject(p,beat->actor);
    if(idx<0)return;
    WCHAR text[104];
    const WCHAR *name=p->drama.roles[idx].name;
    wsprintfW(text,L"%s    %s",*name?name:L"演员",beat->line);
    int size=maxI(11,s->h/26),width=s->w*9/10,height=size*5;
    if(height>s->h/2||width<1)return;
    BITMAPINFO info={0};
    info.bmiHeader=(BITMAPINFOHEADER){40,width,-height,1,32,BI_RGB,0,0,0,0,0};
    U32 *pixels=NULL;
    HDC dc=CreateCompatibleDC(NULL);
    if(!dc)return;
    HBITMAP mask=CreateDIBSection(dc,&info,DIB_RGB_COLORS,(void **)&pixels,NULL,0);
    HFONT font=CreateFontW(-size,0,0,0,600,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,L"Microsoft YaHei UI");
    if(mask&&font){
        HGDIOBJ oldBitmap=SelectObject(dc,mask),oldFont=SelectObject(dc,font);
        RECT area={0,0,width,height};
        FillRect(dc,&area,(HBRUSH)GetStockObject(BLACK_BRUSH));
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
        int h=DrawTextW(dc,text,-1,&area,DT_CENTER|DT_NOPREFIX|DT_WORDBREAK|DT_EDITCONTROL);
        GdiFlush();
        h=limit(h,0,height);
        int y0=s->h-h-size*2;
        for(int y=-size/3;y<h+size/3;y++)for(int x=0;x<width;x++){
            int at=(y0+y)*s->w+(s->w-width)/2+x;
            int alpha=y>=0&&y<h?(int)(pixels[y*width+x]&255):0;
            s->pixels[at]=mixColor(mixColor(s->pixels[at],0x0c151c,153),0xfff8e9,alpha);
        }
        SelectObject(dc,oldFont);SelectObject(dc,oldBitmap);
    }
    if(mask)DeleteObject(mask);
    if(font)DeleteObject(font);
    DeleteDC(dc);
}

enum { NAME_ID=701,IDENTITY,GOAL,MEMORY,DIRECTION,WORLD,FACTS,HIDDEN,PERSONA,STYLE,
    HAIR,HEIGHT_ID,BUILD_ID,FACE_ID,JAW_ID,EYES_ID,NOSE_ID,SKIN_ID,HAIR_ID,COAT_ID,PANTS_ID,
    LOCK0,LOCK1,LOCK2,LOCK3,MASS_ID,POWER_ID,CADENCE_ID,STAMINA_ID,ACTING,DESIGN,IMAGE_ID,CHANNEL,ENDPOINT,MODEL_ID,SECRET,BASE64,
    PHOTO_VIEW,ROUNDS,SAVE_ROLE,ONCE,OPEN_TAKE,CLEAR_TAKE,TRY_ROLE,TAKE_PHOTO,VIEW_BODY,ROTATE,FULL,
    FIT,LOAD_PNG,MULTI_FIT,EXPORT_PNG,TRANSCRIPT,STATUS,STOP_TAKE,LOOK_INFO };
enum { SIZE_X=1060,SIZE_Y=686, TILE_SIZE=220 };
static Provider session[CHANNELS],draft[CHANNELS];
static Rehearsal *job;
static PTP_WORK worker;
static BOOL accepted,closed,fullBody;
static int editing,yaw;
static const WCHAR *const viewNames[]={L"正面   0°",L"斜侧面   45°",L"正侧面   90°"};
static U32 preview[TILE_SIZE*TILE_SIZE];
static BOOL hasPortrait;
static U32 headshot[TILE_SIZE*TILE_SIZE];
static HWND control(HWND w,const WCHAR *type,const WCHAR *text,int x,int y,int width,int h,
                    DWORD style,int id){
    HWND item=CreateWindowExW(0,type,text,WS_VISIBLE|WS_CHILD|style,x,y,width,h,w,
        (HMENU)(UINT_PTR)id,GetModuleHandleW(NULL),NULL);
    SendMessageW(item,WM_SETFONT,(WPARAM)app.regular,TRUE);
    return item;
}
static void label(HWND w,const WCHAR *text,int x,int y,int width){
    control(w,L"STATIC",text,x,y+3,width,22,SS_NOPREFIX,0);
}
static void button(HWND w,int id,int x,int y,int width,const WCHAR *text){
    control(w,L"BUTTON",text,x,y,width,29,WS_TABSTOP|BS_PUSHBUTTON,id);
}
static void field(HWND w,int id,int x,int y,int width,const WCHAR *value,int cap){
    HWND input=control(w,L"EDIT",value,x,y,width,24,
        WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL|(id==SECRET?ES_PASSWORD:0),id);
    SendMessageW(input,EM_SETLIMITTEXT,cap-1,0);
}
static void check(HWND w,int id,int x,int y,int width,const WCHAR *name){
    control(w,L"BUTTON",name,x,y,width,22,WS_TABSTOP|BS_AUTOCHECKBOX,id);
}
static void checked(HWND w,int id,int value){
    SendMessageW(GetDlgItem(w,id),BM_SETCHECK,value?BST_CHECKED:BST_UNCHECKED,0);
}
static void set(HWND w,int id,const WCHAR *value){SetWindowTextW(GetDlgItem(w,id),value);}
static void status(HWND w,const WCHAR *value){set(w,STATUS,value);}
static int choice(HWND w,int id){return (int)SendMessageW(GetDlgItem(w,id),CB_GETCURSEL,0,0);}
static void selectAt(HWND w,int id,int index){SendMessageW(GetDlgItem(w,id),CB_SETCURSEL,index,0);}
static void combo(HWND w,int id,int x,int y,int width,int index){
    HWND list=control(w,L"COMBOBOX",L"",x,y,width,310,WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,id);
    if(id==DESIGN)SendMessageW(list,CB_ADDSTRING,0,(LPARAM)L"跟随表演");
    for(int i=0;i<CHANNELS;i++){
        WCHAR name[40];wsprintfW(name,L"连接 %02d",i+1);
        SendMessageW(list,CB_ADDSTRING,0,(LPARAM)name);
    }
    selectAt(w,id,index);
}
static int numberField(HWND w,int id){
    WCHAR t[8];GetDlgItemTextW(w,id,t,COUNT(t));
    int n=0;
    for(int j=0;t[j];j++){
        if(t[j]<'0'||t[j]>'9')return -1;
        n=n*10+t[j]-'0';
    }
    return n;
}
static void writeNumber(HWND w,int id,int n){
    WCHAR t[16];wsprintfW(t,L"%d",n);set(w,id,n?t:L"");
}
static void writeColor(HWND w,int id,U32 c){
    WCHAR t[16];wsprintfW(t,L"%06X",c);set(w,id,(c||id==COAT_ID)?t:L"");
}
static BOOL readColor(HWND w,int id,U32 *c){
    WCHAR t[8];GetDlgItemTextW(w,id,t,COUNT(t));
    if(!*t){*c=0;return id!=COAT_ID;}
    if(!readTint(t,c))return FALSE;
    if(!*c&&id!=COAT_ID)*c=1;
    return TRUE;
}
static void showLook(HWND w){
    Profile *a=&job->project.profiles[job->index];
    Shape *s=&a->shape;
    Object *o=&job->project.obj[job->index];
    set(w,PERSONA,a->persona);set(w,STYLE,a->style);
    writeNumber(w,HEIGHT_ID,s->height);writeNumber(w,BUILD_ID,s->build);
    writeNumber(w,MASS_ID,a->physique.kg);writeNumber(w,POWER_ID,a->physique.strength);
    writeNumber(w,CADENCE_ID,a->physique.cadence);writeNumber(w,STAMINA_ID,a->physique.endurance);
    writeNumber(w,FACE_ID,s->face);writeNumber(w,JAW_ID,s->jaw);
    writeNumber(w,EYES_ID,s->eyes);writeNumber(w,NOSE_ID,s->nose);
    writeColor(w,SKIN_ID,s->skin);writeColor(w,HAIR_ID,s->hair);
    writeColor(w,COAT_ID,o->color);writeColor(w,PANTS_ID,s->pants);
    checked(w,HAIR,o->appearance);
    for(int i=0;i<4;i++)checked(w,LOCK0+i,a->locks&(1<<i));
}
static void showChannel(HWND w,int index){
    editing=index;
    const Provider *config=&draft[editing];
    set(w,ENDPOINT,config->endpoint);set(w,MODEL_ID,config->model);
    set(w,SECRET,config->token);checked(w,BASE64,config->explicitBase64);
}
#define READ(id,dst) do{memset(dst,0,sizeof(dst));GetDlgItemTextW(w,id,dst,COUNT(dst));}while(0)
static BOOL readChannel(HWND w){
    Provider *config=&draft[editing];
    WCHAR endpoint[512];
    READ(ENDPOINT,endpoint);
    if(lstrcmpW(config->endpoint,endpoint)&&*config->token){
        WCHAR token[512];READ(SECRET,token);
        BOOL reused=!lstrcmpW(token,config->token);
        SecureZeroMemory(token,sizeof token);
        if(reused){
            SecureZeroMemory(config->token,sizeof config->token);
            set(w,SECRET,L"");
            status(w,L"连接地址已改变，已清空旧密钥。请重新输入该服务的密钥。");return FALSE;
        }
    }
    lstrcpyW(config->endpoint,endpoint);
    READ(MODEL_ID,config->model);READ(SECRET,config->token);
    config->explicitBase64=IsDlgButtonChecked(w,BASE64)==BST_CHECKED;
    return TRUE;
}
static BOOL readForm(HWND w){
    if(!readChannel(w))return FALSE;
    Project *p=&job->project;
    Role *r=&p->drama.roles[job->index];
    Profile *a=&p->profiles[job->index];
    Object *o=&p->obj[job->index];
    Shape s={numberField(w,HEIGHT_ID),numberField(w,BUILD_ID),numberField(w,FACE_ID),
        numberField(w,JAW_ID),numberField(w,EYES_ID),numberField(w,NOSE_ID)};
    U32 coat;
    if(!validShape(&s)||!readColor(w,SKIN_ID,&s.skin)||!readColor(w,HAIR_ID,&s.hair)||
       !readColor(w,COAT_ID,&coat)||!readColor(w,PANTS_ID,&s.pants)){
        status(w,L"身高 150–205，体格与鼻深 80–120，脸宽与下颌 85–115，眼距 90–110。颜色为六位 RGB，如 B47748。");return FALSE;
    }
    int mass=numberField(w,MASS_ID),power=numberField(w,POWER_ID);
    int tempo=numberField(w,CADENCE_ID),stamina=numberField(w,STAMINA_ID);
    Physique physique={(U8)mass,(U8)power,(U8)tempo,(U8)stamina};
    if((U32)mass>120||(U32)power>130||(U32)tempo>110||(U32)stamina>130||!validPhysique(physique)){
        status(w,L"体重 45–120 kg，肌力和耐力 70–130%，步频 80–110%。留空为自动。");return FALSE;
    }
    a->physique=physique;
    a->shape=s;o->color=coat;o->appearance=IsDlgButtonChecked(w,HAIR)==BST_CHECKED;
    a->locks=0;
    for(int j=0;j<4;j++)if(IsDlgButtonChecked(w,LOCK0+j)==BST_CHECKED)a->locks|=1<<j;
    a->acting=choice(w,ACTING);a->design=choice(w,DESIGN);a->image=choice(w,IMAGE_ID);
    READ(NAME_ID,r->name);READ(IDENTITY,r->identity);READ(GOAL,r->goal);READ(MEMORY,r->memory);
    READ(DIRECTION,p->drama.direction);READ(WORLD,p->world);
    READ(FACTS,a->publicFacts);READ(HIDDEN,a->privateFacts);
    READ(PERSONA,a->persona);READ(STYLE,a->style);
    if(!*r->name||!*r->goal||!validProject(p)){status(w,L"请填写姓名与初始目标，并检查输入。");return FALSE;}
    return TRUE;
}
#undef READ
// Render the actor alone using the same scene path as playback, including
// the exact saved geometry, without writing camera edits into the shot.
static void previewBody(HWND w){
    Project *p=allocate(sizeof *p);
    setup(p,0);int i=insertObject(p,ACTOR,vec(0,0,0));
    copyLook(p,i,&job->project,job->index);
    set(w,LOOK_INFO,p->profiles[i].photo&&p->faces[i].guides[0].enabled?
        L"三维试镜  /  定妆纹理":L"三维试镜  /  基础材质");
    p->obj[i].base.angle=(float)yaw;
    int cm=p->profiles[i].shape.height;
    pictureCamera(p->cam,cm?cm:(p->obj[i].appearance?171:180),yaw,fullBody);
    Surface s={0};
    int bytes=TILE_SIZE*TILE_SIZE*4;
    s.pixels=preview;s.depth=allocate(bytes);s.ids=allocate(bytes);s.diffuse=allocate(bytes);s.bounce=allocate(bytes);
    render(&s,p,0,0,TILE_SIZE,TILE_SIZE);
    for(int k=0;k<TILE_SIZE*TILE_SIZE;k++)if(!s.ids[k])preview[k]=0xb1b5b3;
    release(s.depth);release(s.ids);release(s.diffuse);release(s.bounce);
    const U32 *pixels=getPhoto(referenceId(p,i,job->photoView));
    BOOL flip=p->faces[i].guides[job->photoView].mirror;
    hasPortrait=pixels!=NULL;
    if(pixels)for(int y=0;y<TILE_SIZE;y++)for(int x=0;x<TILE_SIZE;x++)
        headshot[y*TILE_SIZE+x]=pixels[(y*PHOTO_SIDE/TILE_SIZE)*PHOTO_SIDE+(flip?TILE_SIZE-1-x:x)*PHOTO_SIDE/TILE_SIZE];
    release(p);InvalidateRect(w,NULL,FALSE);
}
static void showPortraits(HDC dc){
    for(int j=0;j<2;j++){
        int x=548+242*j;
        const U32 *pixels=j?preview:hasPortrait?headshot:NULL;
        int side=TILE_SIZE;
        if(pixels){
            BITMAPINFO info={0};
            info.bmiHeader=(BITMAPINFOHEADER){40,side,-side,1,32,BI_RGB,0,0,0,0,0};
            StretchDIBits(dc,x,32,TILE_SIZE,TILE_SIZE,0,0,side,side,pixels,&info,DIB_RGB_COLORS,SRCCOPY);
        }else{
            RECT rect={x,32,x+TILE_SIZE,32+TILE_SIZE};
            FillRect(dc,&rect,(HBRUSH)GetStockObject(LTGRAY_BRUSH));
            SetBkMode(dc,TRANSPARENT);
            DrawTextW(dc,L"载入 PNG 或生成定妆照",-1,&rect,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
        }
    }
}
// Capture the actual native controls without opening a visible test window.
static BOOL captureForm(HWND w){
    BITMAPINFO info={0};
    info.bmiHeader=(BITMAPINFOHEADER){40,SIZE_X,-SIZE_Y,1,32,BI_RGB,0,0,0,0,0};
    U32 *bits=NULL;
    HDC dc=CreateCompatibleDC(NULL);
    if(!dc)return FALSE;
    HBITMAP dib=CreateDIBSection(dc,&info,DIB_RGB_COLORS,(void **)&bits,NULL,0);
    BOOL ok=FALSE;
    if(dib){
        HGDIOBJ old=SelectObject(dc,dib);
        RECT rect={0,0,SIZE_X,SIZE_Y};
        FillRect(dc,&rect,(HBRUSH)(COLOR_BTNFACE+1));
        SendMessageW(w,WM_PRINT,(WPARAM)dc,PRF_CLIENT|PRF_ERASEBKGND|PRF_CHILDREN);
        // Hidden Win32 single-line controls skip their text in WM_PRINT.
        // Render their current values into this offscreen test report only.
        RECT outer;GetWindowRect(w,&outer);
        HGDIOBJ previous=SelectObject(dc,app.regular);
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(28,38,49));
        for(int id=NAME_ID;id<=ROUNDS;id++){
            if(id==HAIR||(id>=LOCK0&&id<=LOCK3)||id==SECRET||id==BASE64)continue;
            HWND input=GetDlgItem(w,id);
            RECT box;GetWindowRect(input,&box);
            box.left-=outer.left;box.right-=outer.left;
            box.top-=outer.top;box.bottom-=outer.top;
            if((id>=ACTING&&id<=CHANNEL)||id==PHOTO_VIEW)box.right-=19;
            FillRect(dc,&box,(HBRUSH)GetStockObject(GRAY_BRUSH));
            box.left++;box.right--;box.top++;box.bottom--;
            FillRect(dc,&box,(HBRUSH)(COLOR_WINDOW+1));box.left+=4;
            WCHAR value[512];
            GetDlgItemTextW(w,id,value,COUNT(value));
            DrawTextW(dc,value,-1,&box,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        }
        SelectObject(dc,previous);
        GdiFlush();
        ok=bitmap(L"Casting-Studio.bmp",SIZE_X,SIZE_Y,bits);
        SelectObject(dc,old);DeleteObject(dib);
    }
    DeleteDC(dc);return ok;
}
static void controls(HWND w){
    Project *p=&job->project;
    Drama *dr=&p->drama;
    Role *r=&dr->roles[job->index];
    Profile *a=&p->profiles[job->index];
    WCHAR line[384];
    wsprintfW(line,L"角色 #%d   ·   第 %d 帧开始   ·   已录 %d 轮   ·   常规 2 秒，负重 5 秒",p->obj[job->index].id,job->start,dr->count);
    label(w,line,16,4,510);
#define ROW(id,n,title,value) label(w,L##title,16,32+n*28,90);field(w,id,109,32+n*28,407,value,COUNT(value))
    ROW(NAME_ID,0,"角色姓名",r->name);
    ROW(IDENTITY,1,"角色身份",r->identity);
    ROW(GOAL,2,"初始目标",r->goal);
    ROW(MEMORY,3,"初始记忆",r->memory);
    ROW(FACTS,4,"公开属性",a->publicFacts);
    ROW(HIDDEN,5,"私人属性",a->privateFacts);
    ROW(PERSONA,6,"性格习惯",a->persona);
    ROW(STYLE,7,"外貌服饰",a->style);
    ROW(WORLD,8,"世界背景",p->world);
    ROW(DIRECTION,9,"开场情境",dr->direction);
#undef ROW
    WCHAR *log=allocate(36000*sizeof(WCHAR));
    const Continuity *carry=&p->prior[job->index];
    if(*carry->notes){lstrcatW(log,carry->notes);lstrcatW(log,L"\r\n");}
    for(int j=0;j<dr->count;j++){
        const Beat *b=&dr->beats[j];
        int index=findObject(p,b->actor);
        wsprintfW(line,L"%04d  %s  ·  %s    %s\r\n",b->first,dr->roles[index].name,actionLabel(b->action),b->line);
        lstrcatW(log,line);
        if(index==job->index){
            const Reaction *x=&p->reactions[j];
            wsprintfW(line,L"   %s   %s   %s\r\n",b->memory,x->mood,x->goal);
            lstrcatW(log,line);
        }
    }
    control(w,L"EDIT",*log?log:L"每个角色单独选模型，可复用连接。自定义属性可写成「专长=修船，习惯=先听后说」。私人信息仅供自己表演。",
        16,318,500,102,WS_BORDER|WS_VSCROLL|ES_READONLY|ES_MULTILINE|WS_TABSTOP,TRANSCRIPT);
    release(log);
    label(w,L"表演",16,430,44);combo(w,ACTING,61,430,103,a->acting);
    label(w,L"设计",178,430,44);combo(w,DESIGN,224,430,115,a->design);
    label(w,L"图像",354,430,44);combo(w,IMAGE_ID,400,430,116,a->image);
    label(w,L"定妆角度",548,4,76);
    HWND views=control(w,L"COMBOBOX",L"",623,3,146,150,WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,PHOTO_VIEW);
    for(int i=0;i<VIEW_TOTAL;i++)SendMessageW(views,CB_ADDSTRING,0,(LPARAM)viewNames[i]);
    selectAt(w,PHOTO_VIEW,job->photoView);
    control(w,L"STATIC",L"",790,7,233,22,SS_NOPREFIX,LOOK_INFO);
    button(w,LOAD_PNG,548,257,96,L"载入 PNG");button(w,MULTI_FIT,649,257,120,L"多角度校准");
    button(w,VIEW_BODY,790,257,75,L"刷新");button(w,ROTATE,869,257,66,L"转身");button(w,FULL,939,257,78,L"全身");
    const WCHAR *shapeNames[]={L"身高 cm",L"体格",L"脸宽",L"下颌",L"眼距",L"鼻深"};
    for(int i=0;i<6;i++){
        label(w,shapeNames[i],548+i*78,290,76);
        field(w,HEIGHT_ID+i,548+i*78,315,69,L"",4);
    }
    const WCHAR *colors[]={L"肤色",L"发色",L"外套",L"裤子"};
    for(int i=0;i<4;i++){
        label(w,colors[i],548+i*98,344,90);field(w,SKIN_ID+i,548+i*98,368,88,L"",7);
    }
    check(w,HAIR,943,369,76,L"长发");
    const WCHAR *locks[]={L"锁性格",L"锁造型描述",L"锁体型五官",L"锁颜色"};
    for(int i=0;i<4;i++)check(w,LOCK0+i,548+i*119,399,119,locks[i]);
    showLook(w);
    button(w,TRY_ROLE,548,428,133,L"AI 设计角色");
    button(w,TAKE_PHOTO,687,428,149,L"AI 生成定妆照");
    button(w,EXPORT_PNG,842,428,174,L"导出 PNG 原图");
    button(w,FIT,838,608,94,L"照片校准");
    label(w,L"编辑连接",16,471,89);combo(w,CHANNEL,109,471,121,a->acting);
    label(w,L"完整 HTTPS 地址",242,471,145);
    field(w,ENDPOINT,390,471,626,L"",COUNT(draft[0].endpoint));
    label(w,L"模型名",16,503,90);field(w,MODEL_ID,109,503,247,L"",COUNT(draft[0].model));
    label(w,L"密钥",374,503,52);field(w,SECRET,427,503,344,L"",COUNT(draft[0].token));
    check(w,BASE64,787,504,240,L"图像请求显式指定 b64_json");
    showChannel(w,a->acting);
    const WCHAR *traits[]={L"体重 kg",L"肌力 %",L"步频 %",L"耐力 %"};
    for(int i=0;i<4;i++){
        label(w,traits[i],16+i*144,535,73);
        field(w,MASS_ID+i,91+i*144,535,56,L"",4);
    }
    label(w,L"留空为自动。新参数用于下一段走位或受力。",598,535,427);
    control(w,L"STATIC",L"手动编辑与预览不联网。连接仅本次运行共享，工程只记编号。AI 操作可能产生费用，发送前请确认角色资料。",16,563,1014,42,SS_NOPREFIX,STATUS);
    button(w,SAVE_ROLE,16,608,120,L"保存设定");
    button(w,ONCE,145,608,98,L"演 1 轮");
    label(w,L"轮次上限",261,608,84);field(w,ROUNDS,346,610,47,L"6",3);
    button(w,OPEN_TAKE,404,608,137,L"开放排演");
    button(w,STOP_TAKE,552,608,138,L"暂停并保留");
    EnableWindow(GetDlgItem(w,STOP_TAKE),FALSE);
    button(w,CLEAR_TAKE,700,608,130,L"清空本镜排演");
    button(w,IDCANCEL,940,608,76,L"取消");
    previewBody(w);
}
static void photoFile(HWND w,BOOL save){
    WCHAR path[MAX_PATH]={0};
    Project *p=&job->project;int i=job->index;
    U64 original=referenceId(p,i,job->photoView);
    if(save&&!original){status(w,L"请先载入或生成定妆照。");return;}
    if(!pick(w,path,PNG_FILE,save))return;
    if(save){
        status(w,exportReference(path,original)?L"定妆原图已保存。":L"写入失败，请使用新的 PNG 文件名。");return;
    }
    U64 id=readReference(path);
    if(!id){status(w,L"无法载入。请选择非交错 8 位 RGB 或 RGBA 的 PNG，文件不超过 12 MiB。");return;}
    BOOL fitted=assignReference(p,i,job->photoView,id);
    yaw=job->photoView*45;
    showLook(w);previewBody(w);
    status(w,fitted?L"已载入照片并初步校准，转身检查后可手动调整。":L"已载入照片，外貌已锁定或轮廓不清晰，保留原值。");
}
static BOOL confirmRequest(HWND w){
    Project *p=&job->project;
    // Confirm every actual destination, including actors who might reply.
    WCHAR *list=allocate((OBJECTS*704+512)*sizeof(WCHAR)),*line=allocate(768*sizeof(WCHAR));
    if(job->task==T_DESIGN)lstrcpyW(list,L"设计角色将发送世界、开场、身份、目标、公开属性与锁定造型。最多一次请求。\r\n");
    else if(job->task==T_PHOTO)wsprintfW(list,L"生成一张%s定妆照，替换此角度的原图。仅发送造型描述、参数和角度，不上传已有照片。不同角度可能出现外貌差异。最多一次请求。\r\n",viewNames[job->photoView]);
    else wsprintfW(list,L"最多 %d 次请求。下列演员各自发送身份、目标、个人记忆、私人属性及现场观察。可见演员公开资料和听到的对白会跨服务传递。\r\n",job->rounds);
    BOOL ok=TRUE;
    for(int i=0;i<p->count;i++){
        if(p->obj[i].type!=ACTOR||((job->task!=T_REHEARSE||job->rounds==1)&&i!=job->index))continue;
        Profile *a=&p->profiles[i];
        int k=job->task==T_PHOTO?a->image:job->task==T_DESIGN&&a->design?a->design-1:a->acting;
        if(!validProvider(&draft[k])){
            wsprintfW(line,L"%s 的连接 %02d 不完整。请在「编辑连接」中配置完整 HTTPS 地址、模型名与密钥。",p->drama.roles[i].name,k+1);
            status(w,line);ok=FALSE;break;
        }
        wsprintfW(line,L"\r\n%s    连接 %02d    %s\r\n%s\r\n",p->drama.roles[i].name,k+1,draft[k].model,draft[k].endpoint);
        lstrcatW(list,line);
        if(i==job->index)job->provider=draft[k];
    }
    if(ok)ok=MessageBoxW(w,list,L"确认向这些服务发送资料，可能计费",MB_OKCANCEL|MB_ICONINFORMATION)==IDOK;
    release(line);release(list);
    return ok;
}
static void CALLBACK runTake(PTP_CALLBACK_INSTANCE instance,PVOID context,PTP_WORK work){
    (void)instance;(void)work;
    Rehearsal *task=context;
    BOOL ok=task->task==T_PHOTO?generatePhoto(task,requestCompletion):
        task->task==T_DESIGN?designRole(task,requestCompletion):rehearse(task,requestCompletion);
    InterlockedExchange(&task->done,ok?1:-1);
}
static void enableForm(HWND w,BOOL enable){
    for(int i=NAME_ID;i<=EXPORT_PNG;i++)EnableWindow(GetDlgItem(w,i),enable);
    EnableWindow(GetDlgItem(w,STOP_TAKE),!enable&&job->task==T_REHEARSE);
}
static BOOL discard;
static void cancel(void){
    if(worker){discard=TRUE;InterlockedExchange(&job->stop,1);}
    else closed=TRUE;
}
static void submitTake(HWND w,int buttonId){
    if(worker||!readForm(w))return;
    if(buttonId==CLEAR_TAKE){
        if(MessageBoxW(w,L"清空本镜头全体演员的排演和新增记忆，恢复原有动作轨道？",L"清空排演",MB_YESNO|MB_ICONQUESTION)==IDYES){
            clearBeats(&job->project);accepted=closed=TRUE;job->start=0;
        }
        return;
    }
    if(buttonId==SAVE_ROLE){accepted=closed=TRUE;return;}
    if(buttonId==LOAD_PNG||buttonId==EXPORT_PNG){photoFile(w,buttonId==EXPORT_PNG);return;}
    if(buttonId==MULTI_FIT){
        if(fitDialog(w,&job->project,job->index,FALSE)){
            showLook(w);previewBody(w);
            status(w,L"已应用多角度校准。点击「保存设定」，返回主窗口后按 Ctrl+S 保存工程。");
        }
        return;
    }
    if(buttonId>=VIEW_BODY&&buttonId<=FIT){
        if(buttonId==ROTATE)yaw=(yaw+45)%360;
        if(buttonId==FULL){fullBody=!fullBody;set(w,FULL,fullBody?L"近景":L"全身");}
        if(buttonId==FIT){
            U64 id=referenceId(&job->project,job->index,job->photoView);
            if(!id||!assignReference(&job->project,job->index,job->photoView,id)){
                status(w,L"当前角度缺图、已锁定或轮廓不清晰。可打开「多角度校准」手动定位。");return;
            }
            showLook(w);
            status(w,L"已按当前角度估算未锁定的参数。请转身检查，保存前仍可手动校正。");
        }else status(w,L"已用相同骨架和造型参数刷新三维预览。");
        previewBody(w);return;
    }
    job->task=buttonId==TRY_ROLE?T_DESIGN:buttonId==TAKE_PHOTO?T_PHOTO:T_REHEARSE;
    job->open=buttonId==OPEN_TAKE;
    job->rounds=job->open?numberField(w,ROUNDS):1;
    if(job->rounds<1||job->rounds>30){
        status(w,L"请设置 1 到 30 轮的调用上限。");return;
    }
    if(job->task==T_REHEARSE&&job->start+2*job->rounds*job->project.fps>60*job->project.fps){
        status(w,L"镜头剩余时间不足，请减少轮次，或从镜头菜单接续排演。");return;
    }
    if(!confirmRequest(w))return;
    job->channels=draft;job->current=job->index;
    job->error[0]=0;job->done=job->stop=job->completed=0;discard=FALSE;
    worker=CreateThreadpoolWork(runTake,job,NULL);
    if(!worker){status(w,L"无法启动模型任务。");return;}
    enableForm(w,FALSE);
    status(w,L"正在等待模型……");SubmitThreadpoolWork(worker);
}
static void progress(HWND w){
    LONG done=InterlockedCompareExchange(&job->done,0,0);
    WCHAR msg[320];
    if(!done){
        wsprintfW(msg,L"已完成 %d / %d 轮。可暂停保留完整回合，取消会放弃本次修改。",job->completed,job->rounds);
        status(w,job->stop?L"已停止后续请求，等待当前连接返回……":job->task==T_PHOTO?L"正在生成定妆照……":
            job->task==T_DESIGN?L"正在设计人物……":msg);
        return;
    }
    WaitForThreadpoolWorkCallbacks(worker,FALSE);
    CloseThreadpoolWork(worker);worker=NULL;
    if(discard){closed=TRUE;return;}
    enableForm(w,TRUE);
    if(job->task==T_REHEARSE){
        if(done>0||(job->stop&&job->completed)){
            accepted=closed=TRUE;return;
        }
        if(job->stop){status(w,L"已暂停，尚无完整回合。");return;}
        wsprintfW(msg,L"%s（连接 %02d） %s",job->project.drama.roles[job->current].name,
            actingChannel(&job->project,job->current)+1,job->error);
        if(job->completed){
            lstrcatW(msg,L"\r\n是否保留已完成的回合？");
            if(MessageBoxW(w,msg,L"排演暂停",MB_YESNO|MB_ICONWARNING)==IDYES){accepted=closed=TRUE;return;}
            job->project.drama=app.project.drama;
            memcpy(job->project.routes,app.project.routes,sizeof job->project.routes);
            memcpy(job->project.reactions,app.project.reactions,sizeof job->project.reactions);
            job->project.frames=app.project.frames;
            job->project.cut=app.project.cut;
            job->project.night=app.project.night;
            job->project.fog=app.project.fog;
        }
        status(w,msg);
    }else if(done<0)status(w,job->error);
    else{
        if(job->task==T_PHOTO)yaw=job->photoView*45;
        showLook(w);previewBody(w);
        status(w,job->task==T_DESIGN?L"角色设计完成。请检查设定和三维试镜，再生成定妆照或保存。":
            job->fitted?L"已生成定妆照并校准三维人物。工程将保存原图和造型参数。":
            L"已生成定妆照。轮廓不清晰或参数已锁定，保留原造型。可另行导出 PNG 原图。");
    }
}
static LRESULT CALLBACK castProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
        case WM_CREATE:controls(w);return 0;
        case WM_CLOSE:cancel();return 0;
        case WM_PAINT:{
            PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);
            showPortraits(dc);EndPaint(w,&ps);return 0;
        }
        case WM_PRINTCLIENT:showPortraits((HDC)wp);return 0;
        case WM_COMMAND:{
            int id=LOWORD(wp);
            if(id==IDCANCEL)cancel();
            else if(id==STOP_TAKE&&worker)InterlockedExchange(&job->stop,1);
            else if(id==PHOTO_VIEW&&HIWORD(wp)==CBN_SELCHANGE&&!worker){
                int view=choice(w,PHOTO_VIEW);
                if((U32)view<VIEW_TOTAL&&readForm(w)){
                    job->photoView=view;yaw=view*45;previewBody(w);
                    status(w,L"载入、生成、导出和照片校准均作用于当前角度。按「多角度校准」调整参考点。");
                }else selectAt(w,PHOTO_VIEW,job->photoView);
            }else if(id==CHANNEL&&HIWORD(wp)==CBN_SELCHANGE&&!worker){
                int next=choice(w,CHANNEL);
                if(next>=0&&readChannel(w))showChannel(w,next);
                else selectAt(w,CHANNEL,editing);
            }else if(id>=SAVE_ROLE&&id<=EXPORT_PNG&&HIWORD(wp)==BN_CLICKED)submitTake(w,id);
            return 0;
        }
        case WM_TIMER:if(worker)progress(w);return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
static BOOL registerCast(void){
    WNDCLASSW wc={0};wc.hInstance=GetModuleHandleW(NULL);wc.lpszClassName=L"EH.Cast";
    wc.lpfnWndProc=castProc;wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
    wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
    return RegisterClassW(&wc)||GetLastError()==ERROR_CLASS_ALREADY_EXISTS;
}
BOOL castControlTest(HWND owner){
    if(!registerCast())return FALSE;
    job=allocate(sizeof *job);
    closed=accepted=FALSE;fullBody=FALSE;yaw=0;
    if(!loadProject(L"Casting.ehp",&job->project)){release(job);job=NULL;return FALSE;}
    job->index=2;job->start=192;
    HWND w=CreateWindowExW(0,L"EH.Cast",L"Smoke",WS_POPUP,0,0,SIZE_X,SIZE_Y,owner,NULL,GetModuleHandleW(NULL),NULL);
    BOOL ok=w!=NULL;
    if(w){
        if(argument(L"--casting")||argument(L"--fit"))ok=ok&&captureForm(w);
        for(int v=VIEW_TOTAL-1;v>=0;--v){
            selectAt(w,PHOTO_VIEW,v);
            SendMessageW(w,WM_COMMAND,MAKEWPARAM(PHOTO_VIEW,CBN_SELCHANGE),0);
            ok=ok&&job->photoView==v&&yaw==v*45&&hasPortrait==(referenceId(&job->project,job->index,v)!=0);
        }
        ok=ok&&fitDialog(w,&job->project,job->index,TRUE);
        selectAt(w,DESIGN,4);selectAt(w,ACTING,2);selectAt(w,IMAGE_ID,9);
        set(w,FACTS,L"爱听潮声");set(w,HIDDEN,L"秘密");set(w,FACE_ID,L"111");
        set(w,MASS_ID,L"331");ok=ok&&!readForm(w);
        set(w,MASS_ID,L"65");set(w,POWER_ID,L"115");set(w,CADENCE_ID,L"93");set(w,STAMINA_ID,L"104");
        SendMessageW(w,WM_COMMAND,ROTATE,0);
        ok=ok&&yaw==45&&job->project.profiles[job->index].shape.face==111;
        SetWindowTextW(GetDlgItem(w,SECRET),L"");
        SendMessageW(w,WM_COMMAND,ONCE,0);
        ok=ok&&!worker&&!closed&&GetDlgItem(w,TRANSCRIPT)!=NULL;
        SetWindowTextW(GetDlgItem(w,GOAL),L"和妹妹一起修复渡船");
        SendMessageW(w,WM_COMMAND,SAVE_ROLE,0);
        Profile *a=&job->project.profiles[job->index];
        ok=ok&&accepted&&!lstrcmpW(job->project.drama.roles[job->index].goal,L"和妹妹一起修复渡船")&&
            a->acting==2&&a->design==4&&a->image==9&&!lstrcmpW(a->privateFacts,L"秘密")&&
            a->physique.kg==65&&a->physique.strength==115&&a->physique.cadence==93&&a->physique.endurance==104;
        DestroyWindow(w);
    }
    release(job);job=NULL;return ok;
}
BOOL castDialog(HWND owner,Project *p,int index,int *frame){
    if(!registerCast())return FALSE;
    memcpy(draft,session,sizeof draft);yaw=0;fullBody=FALSE;
    job=allocate(sizeof *job);job->project=*p;job->index=index;job->start=*frame;
    Role *r=&job->project.drama.roles[index];
    if(!*r->name)wsprintfW(r->name,L"演员%d",p->obj[index].id);
    if(!*r->goal)lstrcpyW(r->goal,L"了解周围的情况。");
    if(p->drama.count)job->start=maxI(*frame,p->drama.beats[p->drama.count-1].last+1);
    closed=accepted=FALSE;
    RECT bounds;GetWindowRect(owner,&bounds);
    HWND w=CreateWindowExW(WS_EX_DLGMODALFRAME,L"EH.Cast",L"自定义演员   /   角色档案、定妆与开放排演",
        WS_CAPTION|WS_SYSMENU,maxI(0,(bounds.left+bounds.right-SIZE_X)/2),maxI(0,(bounds.top+bounds.bottom-SIZE_Y)/2),
        SIZE_X,SIZE_Y,owner,NULL,GetModuleHandleW(NULL),NULL);
    if(w&&SetTimer(w,1,120,NULL)){
        EnableWindow(owner,FALSE);ShowWindow(w,SW_SHOW);
        MSG msg;
        while(!closed&&GetMessageW(&msg,NULL,0,0)>0){
            if(!IsDialogMessageW(w,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        }
        EnableWindow(owner,TRUE);SetActiveWindow(owner);
    }
    if(worker){
        InterlockedExchange(&job->stop,1);WaitForThreadpoolWorkCallbacks(worker,FALSE);
        CloseThreadpoolWork(worker);worker=NULL;
    }
    if(w)DestroyWindow(w);
    if(accepted){
        if(p->drama.count!=job->project.drama.count)*frame=job->start;
        *p=job->project;
        memcpy(session,draft,sizeof session);
    }
    SecureZeroMemory(&job->provider,sizeof job->provider);
    SecureZeroMemory(draft,sizeof draft);
    release(job);job=NULL;
    return accepted;
}
