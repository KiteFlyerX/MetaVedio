#include "ui.h"

#define BG 0x101216
#define PANEL 0x191c22
#define LAYER 0x232730
#define LINE 0x313640
#define TEXT_MAIN 0xf0f2f4
#define MUTED 0xa1acb9
#define GREEN 0x80e5bf
#define GOLD 0xf5bb74
#define DARK 0x112821
static COLORREF rgb(U32 c){return RGB(c>>16,c>>8,c);}
static void rect(int x,int y,int w,int h,U32 color){
    RECT r={x,y,x+w,y+h};
    SetDCBrushColor(app.dc,rgb(color));
    FillRect(app.dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}
static void roundBox(int x,int y,int w,int h,U32 color){
    HGDIOBJ pen=SelectObject(app.dc,GetStockObject(NULL_PEN));
    HGDIOBJ brush=SelectObject(app.dc,GetStockObject(DC_BRUSH));
    SetDCBrushColor(app.dc,rgb(color));RoundRect(app.dc,x,y,x+w+1,y+h+1,9,9);
    SelectObject(app.dc,brush);SelectObject(app.dc,pen);
}
static void label(int x,int y,int w,int h,const WCHAR *str,U32 color,HFONT font,int center){
    RECT area={x,y,x+w,y+h};
    SelectObject(app.dc,font);SetTextColor(app.dc,rgb(color));
    DrawTextW(app.dc,str,-1,&area,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS|(center?DT_CENTER:0));
}
static void hit(int x,int y,int w,int h,int id){
    if(app.hitCount<COUNT(app.hits))app.hits[app.hitCount++]=(Hit){{x,y,x+w,y+h},id};
}
int hitAt(int x,int y){
    for(int i=app.hitCount-1;i>=0;i--)
        if(PtInRect(&app.hits[i].rect,(POINT){x,y}))return app.hits[i].id;
    return 0;
}
static void button(int x,int y,int w,int h,const WCHAR *str,int id,int style){
    U32 bg=style==2?GREEN:style==1?0x28443f:LAYER;
    if(app.hover==id)bg=mixColor(bg,0xffffff,30);
    roundBox(x,y,w,h,bg);
    label(x,y,w,h,str,style==2?DARK:style==1?GREEN:TEXT_MAIN,app.bold,1);
    hit(x,y,w,h,id);
}
static HFONT font(int size,int weight,const WCHAR *face){
    return CreateFontW(-size,0,0,0,weight,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,face);
}
static BITMAPINFO bitmapInfo(int w,int h){
    BITMAPINFO b={0};b.bmiHeader=(BITMAPINFOHEADER){40,w,-h,1,32,BI_RGB,0,0,0,0,0};
    return b;
}
static void canvas(void){
    if(!app.dc){
        app.dc=CreateCompatibleDC(NULL);
        app.regular=font(14,400,L"Microsoft YaHei UI");app.bold=font(14,600,L"Microsoft YaHei UI");
        app.small=font(12,400,L"Microsoft YaHei UI");app.mono=font(15,500,L"Consolas");
        app.title=font(18,700,L"Microsoft YaHei UI");SetBkMode(app.dc,TRANSPARENT);
    }
    if(app.canvasW!=app.w||app.canvasH!=app.h){
        if(app.canvas){SelectObject(app.dc,app.previous);DeleteObject(app.canvas);}
        BITMAPINFO b=bitmapInfo(app.w,app.h);
        app.canvas=CreateDIBSection(app.dc,&b,DIB_RGB_COLORS,(void **)&app.image,NULL,0);
        if(!app.canvas)ExitProcess(ERROR_OUTOFMEMORY);
        app.previous=(HBITMAP)SelectObject(app.dc,app.canvas);
        app.canvasW=app.w;app.canvasH=app.h;
    }
}
void disposeUI(void){
    SelectObject(app.dc,app.previous);DeleteObject(app.canvas);DeleteDC(app.dc);
    DeleteObject(app.regular);DeleteObject(app.bold);DeleteObject(app.small);
    DeleteObject(app.title);DeleteObject(app.mono);
}
static void topBar(void){
    rect(0,0,app.w,56,PANEL);
    roundBox(15,12,32,32,GREEN);
    label(15,12,32,32,L"EH",DARK,app.mono,1);
    label(58,0,132,56,L"电子好莱坞",TEXT_MAIN,app.title,0);
    const WCHAR *cmds[]={L"新建",L"示例",L"打开",L"保存",L"另存为",L"撤销",L"重做"};
    int x=198;
    for(int i=0;i<COUNT(cmds);i++){
        int w=i==4?72:56;
        button(x,13,w,30,cmds[i],NEW_PROJECT+i,0);x+=w+5;
    }
    const WCHAR *name=app.path;
    for(const WCHAR *p=app.path;*p;p++)if(*p==L'\\')name=p+1;
    WCHAR text[MAX_PATH+16];wsprintfW(text,L"%s%s",app.dirty?L"●  ":L"",*name?name:L"未命名工程");
    label(x+12,0,maxI(0,app.w-x-364),56,text,app.dirty?GOLD:MUTED,app.regular,0);
    wsprintfW(text,L"%d 集 / 镜头 %02d ▾",app.book.episode[app.book.current],app.book.current+1);
    button(app.w-348,13,127,30,text,SHOTS_MENU,0);
    button(app.w-212,13,76,30,L"使用指南",GUIDE,0);
    button(app.w-125,11,109,34,L"导出  ↗",EXPORT,2);
}
static void objects(int bottom){
    rect(0,58,192,bottom-58,PANEL);
    WCHAR count[32];wsprintfW(count,L"场景对象    %02d",app.project.count);
    label(16,64,130,36,count,TEXT_MAIN,app.bold,0);
    button(133,70,23,23,L"↑",SCROLL_UP,0);button(160,70,23,23,L"↓",SCROLL_DOWN,0);
    int visible=minI(OBJECTS,(bottom-104-193)/32);
    app.first=limit(app.first,0,maxI(0,app.project.count-visible));
    for(int i=app.first;i<app.project.count&&i<app.first+visible;i++){
        int y=103+(i-app.first)*32;
        Object *o=&app.project.obj[i];
        if(i==app.selected||app.hover==CHOOSE+i)roundBox(8,y,176,30,i==app.selected?0x29423f:LAYER);
        roundBox(19,y+9,11,11,o->color);
        WCHAR str[80];
        const WCHAR *name=app.project.drama.roles[i].name;
        if(o->type==ACTOR&&*name)wsprintfW(str,L"AI   %s",name);
        else if(o->type==GROUND&&o->appearance)wsprintfW(str,L"湿滑地面  %02d",o->id);
        else wsprintfW(str,L"%s  %02d",typeName[o->type],o->id);
        label(41,y,103,30,str,i==app.selected?GREEN:TEXT_MAIN,app.regular,0);
        if(o->count)label(145,y,26,30,L"◆",GOLD,app.small,1);
        hit(8,y,176,30,CHOOSE+i);
    }
    if(!app.project.count)label(16,104,167,48,L"从下方添加第一个对象",MUTED,app.small,0);
    int y=bottom-187;
    rect(12,y,168,1,LINE);label(16,y+2,150,34,L"添加到场景",MUTED,app.small,0);
    for(int i=0;i<4;i++)button(12+(i%2)*86,y+35+(i/2)*36,81,30,typeName[i],ADD+i,0);
    button(12,y+107,81,30,L"街区",ADD+STREET,0);button(98,y+107,81,30,L"导入资产",IMPORT,0);
    button(12,y+143,81,30,L"发布资产",PUBLISH,0);button(98,y+143,81,30,L"派生副本",FORK,0);
}
static void field(int x,int y,const WCHAR *name,float value,int id){
    WCHAR text[48];
    int v=(int)(value*100+(value<0?-.5f:.5f));
    int absV=v<0?-v:v;
    wsprintfW(text,L"%s%d.%02d",v<0?L"-":L"",absV/100,absV%100);
    label(x,y,78,26,name,MUTED,app.regular,0);
    if(id>=0){
        button(x+77,y,28,25,L"−",LESS+id,0);button(x+182,y,28,25,L"+",MORE+id,0);
    }else label(x+182,y,28,25,L"锁定",GOLD,app.small,1);
    label(x+106,y,75,26,text,TEXT_MAIN,app.mono,1);
}
static void keyTools(int x,int y){
    button(x,y,76,28,L"加关键帧",KEY_ADD,1);button(x+81,y,55,28,L"删除帧",KEY_DELETE,0);
    button(x+141,y,69,28,app.hold?L"保持":L"线性",INTERPOLATION,0);
}
static void properties(int bottom){
    int x=app.w-222,y=110;
    rect(x-12,58,234,bottom-58,PANEL);
    button(x,69,66,29,L"对象",TAB_ITEM,app.tab==0);
    button(x+71,69,68,29,L"摄影机",TAB_CAMERA,app.tab==1);
    button(x+144,69,66,29,L"镜头",TAB_SHOT,app.tab==2);
    Object *o=selected();
    Project *p=&app.project;
    if(!app.tab){
        if(!o){label(x,y,204,30,L"请从左侧选择对象",MUTED,app.regular,0);return;}
        Pose a=stagePose(p,o,app.frame,NULL);
        BOOL locked=carryProp(o)&&usesCargo(p,o->id);
        field(x,y,L"位置 X",a.position.x,locked?-1:POS_X);field(x,y+29,L"位置 Y",a.position.y,locked?-1:POS_Y);
        field(x,y+58,L"高度 Z",a.position.z,locked?-1:POS_Z);field(x,y+87,L"转向 °",a.angle,locked?-1:ANGLE);
        if(carryProp(o)){
            if(o->type==CARGO){
                field(x,y+116,L"质量 kg",o->base.pose,locked?-1:CARGO_MASS);
                if(!locked)label(x,y+145,210,24,L"1–40 kg   ·   按住 Shift 每次调整 10 kg",MUTED,app.small,0);
            }
            rect(x,y+176,210,1,LINE);
            if(locked){
                label(x,y+187,210,27,L"已参与搬运，位置和质量已锁定",GOLD,app.bold,0);
                label(x,y+217,210,24,L"撤销动作或选中演员按 A 清空排演。",MUTED,app.small,0);
            }else{
                label(x,y+187,210,27,L"选中演员按 Ctrl+5 搬运",GREEN,app.bold,0);
                label(x,y+217,210,24,L"箱子放在演员正前方的工作台上。",MUTED,app.small,0);
                label(x,y+241,210,24,L"可水平拖动空台，两台须同高同向。",MUTED,app.small,0);
                button(x,y+305,100,27,L"复制对象",DUPLICATE,0);
                button(x+110,y+305,100,27,L"删除对象",REMOVE,0);
            }
            if(o->type==CARGO){
                const WCHAR *state=o->appearance?L"右把手湿滑":L"双侧把手干燥";
                if(locked)label(x,y+270,210,27,state,MUTED,app.regular,0);
                else button(x,y+270,210,27,o->appearance?L"右把手湿滑 · 点击擦干":L"把手干燥 · 点击使右侧湿滑",HANDLE_WET,o->appearance);
            }
            return;
        }
        BOOL fixed=haulActor(p,o);
        field(x,y+116,L"宽度 ×",o->size.x,fixed?-1:SCALE_X);field(x,y+145,L"深度 ×",o->size.y,fixed?-1:SCALE_Y);
        field(x,y+174,L"高度 ×",o->size.z,fixed?-1:SCALE_Z);
        button(x,y+206,o->type==ACTOR?60:100,27,L"配色",COLOR,0);
        if(o->type==ACTOR){
            button(x+65,y+206,66,27,o->appearance?L"长发":L"短发",APPEARANCE,0);
            if(p->drama.count&&app.frame>=p->drama.beats[0].first&&!crossingTrack(p,o,app.frame)){
                const Beat *b=speakingAt(p,app.frame);
                const WCHAR *state=seatAt(p,o->id,app.frame)?L"就座中":L"等待";
                if(b&&b->actor==o->id)state=b->action==STAY&&*b->line?L"说话":actionLabel(b->action);
                if(b&&teamMember(b,p->routes+(b-p->drama.beats),o->id)){
                    const TeamLift *t=&p->routes[b-p->drama.beats].team;
                    float phase=beatPhase(b,app.frame),age=phase*t->seconds-t->crossing.onset;
                    state=actionLabel(TEAM_LIFT);
                    if(t->crossing.stride&&age>=0){
                        if(t->crossing.lower&&age>.30f)state=L"放回地面";
                        else if(age<REBALANCE)state=age<.30f?L"失衡":L"补步";
                        if(t->crossing.knees){
                            LoadPose load=teamLoad(b,p->routes+(b-p->drama.beats),o->id==t->peer,phase);
                            const Protection *g=&load.protect;
                            if(g->side)state=load.reach==0?L"站稳":g->age<.16f?L"松手":
                                g->shared>0?L"借力":g->shared<0?L"托扶":
                                g->palmForce?L"撑地":g->kneeForce?L"单膝跪地":
                                g->age>1.6f?L"起身":g->down?L"屈膝":g->helper?L"伸手":L"稳住";
                        }
                    }
                }
                if(b&&skidPeer(b,p->routes+(b-p->drama.beats),o->id))
                    state=p->routes[b-p->drama.beats].carry.skid.assist?L"接应":L"观察";
                if(braceMember(b,o->id)&&p->routes[b-p->drama.beats].brace.event){
                    int event=p->routes[b-p->drama.beats].brace.event;
                    BOOL peer=o->id==b->target;
                    state=event==PREPARED_PUSH?(peer?L"斜推":L"绷紧"):event==OBLIQUE_PUSH?(peer?L"斜推":L"突受推"):
                        event==PARTNER_PUSH?(peer?L"推肩":L"受推"):event==PARTNER_PULL?
                        (peer?L"牵拉":L"被拉"):(peer?L"接撞":L"偏撞");
                }else if(braceMember(b,o->id)&&o->id==b->target)
                    state=p->routes[b-p->drama.beats].brace.slick?L"滑袖搀扶":
                        p->routes[b-p->drama.beats].brace.assist?L"搀扶":L"观察";
                button(x+136,y+206,74,27,state,AI_CAST,1);
            }else button(x+136,y+206,74,27,o->walk?L"行走中":L"静止",WALK,o->walk);
            field(x,y+237,L"摆臂 °",a.pose,JOINT);
        }
        if(o->type==CHAIR){
            int actor=findObject(p,seatOwner(p,o->id,app.frame));
            WCHAR info[80];
            if(actor>=0)wsprintfW(info,L"已占用    %s",p->drama.roles[actor].name);
            else lstrcpyW(info,o->count?L"移动道具 · 不可入座":L"空位 · 可供演员入座");
            label(x,y+237,209,28,info,GREEN,app.regular,0);
        }
        if(o->type==BOX&&o->size.z>.4f&&o->size.y>.5f)
            button(x+110,y+206,100,27,o->appearance?L"切换为素面":L"切换为石墙",APPEARANCE,o->appearance);
        if(o->type==GROUND){
            if(!o->count)button(x+110,y+206,100,27,o->appearance?L"湿滑 · 擦干":L"干燥 · 打湿",HANDLE_WET,o->appearance);
            label(x,y+237,210,28,o->count?L"仅静态地面参与合抬摩擦计算":
                o->appearance?L"拖至合抬落脚处，可调宽度和深度":L"打湿后可影响直线横移合抬",MUTED,app.small,0);
        }
        keyTools(x,y+270);
        button(x,y+305,100,27,L"复制对象",DUPLICATE,0);
        button(x+110,y+305,100,27,L"删除对象",REMOVE,0);
        if(bottom>476&&o->type==ACTOR){
            button(x,y+338,100,27,L"保存动作",MOTION_SAVE,0);
            button(x+110,y+338,100,27,L"读取动作",MOTION_LOAD,0);
        }
        if(bottom>516){
            WCHAR meta[80];wsprintfW(meta,L"实例 #%d    关键帧 %d    版本 %d",o->id,o->count,o->revision);
            label(x,y+371,210,22,meta,MUTED,app.small,0);
        }
    }else if(app.tab==1){
        Camera *c=&p->cam[activeCam()];
        const WCHAR *modes[]={L"自由机位",L"目标注视",L"背后跟随",L"偏移跟随"};
        button(x,y,100,26,modes[c->mode],MODE,1);button(x+110,y,100,26,L"绑定选中项",BIND,0);
        field(x,y+31,L"视场角 °",c->fov,FOV);
        if(c->mode<CHASE){
            Pose base={c->eye,c->yaw,c->pitch};
            Pose a=evaluate(&base,c->keys,c->count,app.frame);
            field(x,y+60,L"机位 X",a.position.x,EYE_X);
            field(x,y+89,L"机位 Y",a.position.y,EYE_Y);
            field(x,y+118,L"机位 Z",a.position.z,EYE_Z);
            if(c->mode==FREE){
                field(x,y+147,L"水平 °",a.angle,YAW);field(x,y+176,L"俯仰 °",a.pose,PITCH);
            }
            keyTools(x,y+208);
        }else{
            field(x,y+60,L"横向偏移",c->offset.x,OFF_X);field(x,y+89,L"前后偏移",c->offset.y,OFF_Y);
            field(x,y+118,L"垂直偏移",c->offset.z,OFF_Z);field(x,y+147,L"平滑 秒",c->smooth,SMOOTH);
        }
        WCHAR target[64];wsprintfW(target,L"机位 %c    目标 #%d   关键帧 %d",'A'+activeCam(),c->target,c->count);
        label(x,y+243,210,24,target,MUTED,app.small,0);
        button(x,y+273,210,29,L"从当前帧切到机位 B",CUT,0);
        button(x,y+309,100,27,L"保存预设",PRESET_SAVE,0);
        button(x+110,y+309,100,27,L"读取预设",PRESET_LOAD,0);
    }else{
        WCHAR info[80];wsprintfW(info,L"%d fps    ·    共 %d 帧",p->fps,p->frames);
        label(x,y,210,27,info,TEXT_MAIN,app.bold,0);
        field(x,y+32,L"时长 秒",(float)p->frames/(float)p->fps,DURATION);
        button(x,y+66,210,29,L"帧率   24 / 25 / 30",FPS,0);
        const WCHAR *seasons[]={L"春季",L"夏季",L"秋季",L"冬季"};
        button(x,y+108,210,29,seasons[p->season],SEASON,1);
        const WCHAR *events[]={L"切换机位",L"入夜",L"起雾"};
        int value[]={p->cut,p->night,p->fog};
        for(int i=0;i<3;i++){
            if(value[i]<p->frames)wsprintfW(info,L"%s    第 %d 帧",events[i],value[i]);
            else wsprintfW(info,L"%s    未启用",events[i]);
            button(x,y+146+i*36,210,29,info,CUT+i,0);
        }
        label(x,y+258,216,24,L"点击在当前帧设置，再点取消。",MUTED,app.small,0);
        field(x,y+285,L"光照角 °",p->lightAngle,LIGHT_YAW);
        button(x,y+318,100,27,L"保存光照",LIGHT_SAVE,0);
        button(x+110,y+318,100,27,L"读取光照",LIGHT_LOAD,0);
    }
}
// Bilinear display scaling keeps sub-pixel branches and hair from breaking
// into isolated pixels. Cache the result for hover and menu repaints.
static void displayFrame(int x,int y,int w,int h){
    static U32 *scaled;
    static int lastW,lastH;
    Surface *s=&app.viewport;
    if(w<=0||h<=0)return;
    if(w>MAX_W||h>MAX_H){
        BITMAPINFO b=bitmapInfo(s->w,s->h);
        StretchDIBits(app.dc,x,y,w,h,0,0,s->w,s->h,s->pixels,&b,DIB_RGB_COLORS,SRCCOPY);
        lastW=0;return;
    }
    if(!scaled)scaled=allocate(MAX_W*MAX_H*sizeof(U32));
    if(app.renderNeeded||w!=lastW||h!=lastH){
        lastW=w;lastH=h;
        for(int j=0;j<h;j++){
            float v=clamp((j+.5f)*s->h/h-.5f,0,(float)s->h-1);
            int row=(int)v,fy=(int)((v-row)*256);
            U32 *a=s->pixels+row*s->w,*b=s->pixels+minI(row+1,s->h-1)*s->w;
            for(int i=0;i<w;i++){
                float u=clamp((i+.5f)*s->w/w-.5f,0,(float)s->w-1);
                int c=(int)u,d=minI(c+1,s->w-1),fx=(int)((u-c)*256);
                scaled[j*w+i]=mixColor(mixColor(a[c],a[d],fx),mixColor(b[c],b[d],fx),fy);
            }
        }
    }
    BITMAPINFO info=bitmapInfo(w,h);
    SetDIBitsToDevice(app.dc,x,y,w,h,0,0,0,h,scaled,&info,DIB_RGB_COLORS);
}
static void viewport(int bottom){
    int x=194,w=app.w-430,y=101,h=bottom-y-4;
    rect(x,58,w,39,PANEL);
    button(x+8,64,74,26,L"按时间轴",AUTO_CAM,app.cam<0);
    button(x+88,64,66,26,L"机位 A",CAM_A,app.cam==0);
    button(x+160,64,66,26,L"机位 B",CAM_B,app.cam==1);
    button(x+242,64,98,26,L"AI 排演   A",AI_CAST,2);
    button(x+348,64,84,26,L"+ 座椅",ADD+CHAIR,0);
    if(w>=694)button(x+440,64,93,26,L"人体   F2",INSPECT,0);
    if(app.project.drama.count&&w>=846){
        WCHAR turns[48];wsprintfW(turns,L"已记录 %d 轮",app.project.drama.count);
        label(x+544,64,138,26,turns,GOLD,app.regular,0);
    }
    const WCHAR *quality[]={L"自动",L"流畅",L"清晰",L"原画"};
    WCHAR info[80];wsprintfW(info,L"%s   %d × %d",quality[app.quality],app.viewport.w,app.viewport.h);
    button(x+w-155,64,146,26,info,QUALITY,0);
    int vw=minI(w,h*16/9),vh=vw*9/16;
    x+=(w-vw)/2;y+=(h-vh)/2;
    app.area=(RECT){x,y,x+vw,y+vh};
    displayFrame(x,y,vw,vh);
    hit(x,y,vw,vh,VIEWPORT);
    if(app.viewport.missing){
        roundBox(x+12,y+12,238,30,BG);
        label(x+12,y+12,238,30,L"跟随目标丢失，请重新绑定",GOLD,app.bold,1);
    }
}
static void timeline(int y){
    Project *p=&app.project;
    rect(0,y,app.w,app.h-y,PANEL);
    button(15,y+9,32,29,L"|‹",REWIND,0);button(51,y+9,32,29,L"‹",PREV,0);
    button(87,y+9,68,29,app.playing?L"暂停":L"播放",PLAY,2);
    button(159,y+9,32,29,L"›",NEXT,0);button(195,y+9,32,29,L"›|",END_FRAME,0);
    WCHAR t[128];wsprintfW(t,L"%04d / %04d  %d fps",app.frame,p->frames-1,p->fps);
    label(243,y+7,172,32,t,TEXT_MAIN,app.mono,0);
    Object *o=selected();
    if(o&&o->type==ACTOR){
        BOOL partner=FALSE;
        for(int i=0;i<p->count;i++)if(p->obj[i].type==ACTOR&&p->obj[i].id!=o->id)partner=TRUE;
        BOOL exchange=partner&&GetKeyState(VK_CONTROL)<0;
        int slots=app.dropMenu?7:exchange?8:partner?9:7;
        int step=minI(146,(app.w-420-9)/slots),left=app.w-9-slots*step;
        BOOL compact=step<120;
        BOOL floorBox=FALSE,tableBox=FALSE;
        int at=p->drama.count?p->drama.beats[p->drama.count-1].last:app.frame;
        float ground=stagePose(p,o,at,NULL).position.z;
        for(int i=0;i<p->count;i++)if(p->obj[i].type==CARGO){
            float h=placedCargo(p,p->obj+i,at).position.z-ground;
            if(h==0)floorBox=TRUE;
            if(h>.799f&&h<.801f)tableBox=TRUE;
        }
        if(app.dropMenu){
            BOOL balance=app.dropMenu==BALANCE_MENU;
            const WCHAR *directions[]={L"前扑 ↑",L"后仰 ↓",L"左倒 ←",L"右倒 →",L"向前 ↑",L"向后 ↓",L"向左 ←",L"向右 →"};
            for(int k=0;k<4;k++)button(left+k*step,y+9,step-6,29,directions[k+4*balance],DROP_FORWARD+k,1);
            button(left+4*step,y+9,step-6,29,app.effort==1?L"轻 T":app.effort==3?L"重 T":L"中 T",LOCAL_EFFORT,2);
            if(balance)button(left+5*step,y+9,step-6,29,L"跌倒 F3",DROP_MENU,0);
            else button(left+5*step,y+9,step-6,29,app.holdDrop?L"留地 R":L"起身 R",DROP_ENDING,app.holdDrop?0:2);
            button(left+6*step,y+9,step-6,29,balance?L"返回 F4":L"返回 F3",app.dropMenu,0);
        }else if(exchange){
            BOOL mirror=GetKeyState(VK_SHIFT)<0;
            const WCHAR *power=app.effort==1?L"轻 T":app.effort==3?L"重 T":L"中 T";
            button(left+7*step,y+9,step-6,29,power,LOCAL_EFFORT,2);
            button(left,y+9,step-6,29,mirror?L"反侧推肩 U":L"推肩 U",LOCAL_PUSH,1);
            button(left+step,y+9,step-6,29,mirror?L"反侧牵拉 L":L"抓袖拉 L",LOCAL_PULL,1);
            button(left+2*step,y+9,step-6,29,mirror?L"反侧碰撞 I":L"偏撞 I",LOCAL_HIT,1);
            button(left+3*step,y+9,step-6,29,mirror?L"反侧斜推 H":L"突然斜推 H",LOCAL_SURPRISE,1);
            button(left+4*step,y+9,step-6,29,mirror?L"反侧绷紧 B":L"提前绷紧 B",LOCAL_PREPARE,1);
        }else if(floorBox){
            BOOL shift=GetKeyState(VK_SHIFT)<0;
            const WCHAR *lift=shift?L"谨慎合抬":compact?L"双人合抬":L"双人合抬 Ctrl+7";
            const WCHAR *recover=shift?L"各自起身":compact?L"中途松力":L"中途松力 Ctrl+8";
            button(left,y+9,step-6,29,lift,LOCAL_TEAM,1);
            button(left+step,y+9,step-6,29,recover,LOCAL_YIELD,1);
        }else if(tableBox){
            button(left,y+9,step-6,29,compact?L"打滑接应":L"打滑接应 Ctrl+G",LOCAL_SKID,1);
            button(left+step,y+9,step-6,29,compact?L"独自打滑":L"独自打滑 Ctrl+J",LOCAL_ALONE,0);
        }else{
            button(left,y+9,step-6,29,compact?L"拿空杯":L"拿空杯 Ctrl+1",LOCAL_CUP,0);
            button(left+step,y+9,step-6,29,compact?L"拿瓶装水":L"拿瓶装水 Ctrl+2",LOCAL_BOTTLE,0);
        }
        if(!exchange&&!app.dropMenu){
            const Beat *active=speakingAt(p,app.frame);
            BOOL steer=app.walkPick==2||(!app.walkPick&&active&&active->action==WALK_TO&&active->actor==o->id&&
                active==p->drama.beats+p->drama.count-1&&app.frame<active->last);
            if(steer&&!app.walkPick)button(left+(slots-2)*step,y+9,step-6,29,L"续走 F7",WALK_EXTEND,2);
            else button(left+(slots-2)*step,y+9,step-6,29,compact?L"平衡 F4":L"受力站稳 F4",BALANCE_MENU,2);
            button(left+(slots-1)*step,y+9,step-6,29,app.walkPick?L"取消 Esc":steer?L"改道 F6":L"走到 F5",
                steer?WALK_REDIRECT:WALK_POINT,app.walkPick?2:1);
            button(left+2*step,y+9,step-6,29,compact?L"搬重箱":L"搬重箱 Ctrl+3",LOCAL_CRATE,0);
            button(left+3*step,y+9,step-6,29,compact?L"摆台放箱":L"摆台放箱 Ctrl+4",CARRY_SET,1);
            int last=p->drama.count-1;
            if(last>=0&&p->drama.beats[last].action==HAUL&&dropped(p->routes+last)&&p->drama.beats[last].actor!=o->id)
                button(left+4*step,y+9,step-6,29,compact?L"目击反应":L"目击反应 Ctrl+6",LOCAL_WITNESS,1);
            else button(left+4*step,y+9,step-6,29,compact?L"搬到空台":L"搬到空台 Ctrl+5",LOCAL_HAUL,1);
        }
        if(partner&&!app.dropMenu){
            const WCHAR *brace=GetKeyState(VK_SHIFT)<0?L"光滑袖料":compact?L"同伴搀扶":L"同伴搀扶 Ctrl+9";
            button(left+5*step,y+9,step-6,29,brace,LOCAL_BRACE,1);
            button(left+6*step,y+9,step-6,29,compact?L"自己站稳":L"自己站稳 Ctrl+0",LOCAL_RECOVER,0);
        }
    }else if(carryProp(o)&&app.tab!=1){
        label(app.w-455,y+7,440,32,L"选中演员     Ctrl+4  摆台放箱      Ctrl+5  搬到空台",MUTED,app.small,0);
    }else label(app.w-455,y+7,440,32,L"空格  播放      ← →  逐帧      K  关键帧      Ctrl + S  保存",MUTED,app.small,0);
    int x=110,w=app.w-x-27;
    int span=maxI(1,p->frames-1);
    for(int i=0;i<=10;i++){
        int col=x+w*i/10;
        wsprintfW(t,L"%d",span*i/10);
        label(col-21,y+41,42,19,t,MUTED,app.small,1);
        rect(col,y+61,1,50,LINE);
    }
    label(18,y+62,90,22,L"摄影机",MUTED,app.regular,0);
    label(18,y+89,90,22,app.tab==1?L"机位关键帧":L"对象关键帧",MUTED,app.regular,0);
    int split=limit(w*p->cut/span,0,w);
    if(split){rect(x,y+63,split,20,0x304c64);label(x+8,y+62,split-8,22,L"A",TEXT_MAIN,app.mono,0);}
    if(split<w){rect(x+split,y+63,w-split,20,0x345b50);label(x+split+8,y+62,w-split-8,22,L"B",TEXT_MAIN,app.mono,0);}
    rect(x,y+90,w,19,LAYER);
    if(p->night<p->frames)rect(x+w*p->night/span,y+90,w-w*p->night/span,19,0x433e61);
    Camera *c=&p->cam[activeCam()];
    Key *keys=app.tab==1?c->keys:o?o->keys:NULL;
    int n=app.tab==1?c->count:o?o->count:0;
    for(int i=0;i<n;i++)if(keys[i].frame<p->frames)
        label(x+w*keys[i].frame/span-8,y+87,16,24,L"◆",GOLD,app.small,1);
    for(int j=0;j<p->drama.count;j++){
        const Beat *b=&p->drama.beats[j];
        if(b->first>=p->frames)break;
        int left=x+w*b->first/p->frames,right=x+w*minI(p->frames,b->last+1)/p->frames;
        rect(left,y+84,maxI(1,right-left-1),4,p->obj[findObject(p,b->actor)].color);
    }
    int pos=x+w*app.frame/span;
    rect(pos-1,y+59,2,54,GREEN);rect(pos-4,y+57,8,6,GREEN);
    app.track=(RECT){x,y+40,x+w,y+115};hit(x-8,y+40,w+16,75,SEEK);
    rect(0,y+119,app.w,27,BG);
    label(16,y+119,app.w-285,26,app.notice,MUTED,app.small,0);
    wsprintfW(t,L"CPU   /   %d 个三角形     ·     %c 机位",app.viewport.triangles,'A'+activeCam());
    label(app.w-250,y+119,242,26,t,GREEN,app.small,1);
}
static void studyPanel(void){
    const Project *p=&app.project;
    Inspection v=app.body;
    // Lock local facial views only for drawing. Returning from a close-up
    // restores the chosen body mode without changing the project.
    BOOL faceOnly=(v.visible&~FACE_MASK)==0;
    if(faceOnly)v.follow=FALSE;
    int width=app.w-334,top=62,h=app.h-top-84,side=width+24;
    int count=0;
    for(int j=0;j<PART_COUNT;j++)if(v.visible&PART_BIT(j))count++;
    if(app.renderNeeded){
        float scale=clamp(980.f/width,0,1);
        if(h*scale>900)scale=900.f/h;
        inspectBody(&app.viewport,p,app.actor,app.frame,v,(int)(width*scale),(int)(h*scale));
    }
    rect(0,0,app.w,app.h,BG);
    rect(0,0,app.w,54,PANEL);
    button(14,10,116,34,L"返回片场   Esc",INSPECT,0);
    label(150,7,174,40,L"人体结构查看器",TEXT_MAIN,app.title,0);
    button(320,10,88,34,L"整身装配",STUDY_ALL,v.visible==ALL_PARTS);
    button(416,10,72,34,L"骨架",STUDY_BONES,v.visible==BONES_MASK);
    button(496,10,72,34,L"肌群",STUDY_MUSCLE,v.visible==MUSCLE_MASK);
    button(576,10,72,34,L"器官",STUDY_ORGANS,v.visible==ORGAN_MASK);
    button(656,10,72,34,L"面部",STUDY_FACE,v.visible==FACE_MASK);
    button(app.w-211,10,120,34,p->drama.roles[app.actor].name,STUDY_NEXT,1);
    button(app.w-84,10,70,34,L"换演员",STUDY_NEXT,0);
    displayFrame(12,top,width,h);
    app.area=(RECT){12,top,width+12,top+h};
    hit(12,top,width,h,STUDY_AREA);
    const WCHAR *mode=faceOnly?L"面部特写":v.follow?L"跟随表演":L"标准站姿";
    WCHAR title[64];
    wsprintfW(title,L"%s   /   %s",mode,v.selected>=0?partNames[v.selected]:L"分层观察");
    label(30,top+10,340,30,title,TEXT_MAIN,app.title,0);
    if(v.selected>=0)button(30,top+48,92,28,L"返回组合",STUDY_BACK,1);
    button(26,top+h-44,62,30,L"正面",STUDY_FRONT,0);
    button(96,top+h-44,62,30,L"侧面",STUDY_SIDE,0);
    button(166,top+h-44,62,30,L"背面",STUDY_REAR,0);
    int center=(228+width-213)/2;
    if(faceOnly){
        label(center-104,top+h-44,208,30,L"固定头部   ·   表情随时间播放",GREEN,app.regular,1);
    }else{
        button(center-98,top+h-44,94,30,L"跟随表演",STUDY_FOLLOW,v.follow);
        button(center+4,top+h-44,94,30,L"标准站姿",STUDY_REST,!v.follow);
    }
    button(width-213,top+h-44,50,30,L"−",STUDY_OUT,0);
    button(width-155,top+h-44,92,30,L"重置视角",STUDY_RESET,0);
    button(width-55,top+h-44,50,30,L"+",STUDY_IN,0);
    rect(side,top,300,h,PANEL);
    WCHAR info[120];
    wsprintfW(info,L"显示部件     %02d / %02d",count,PART_COUNT);
    label(side+12,top+5,282,30,info,TEXT_MAIN,app.bold,0);
    label(side+12,top+31,282,22,L"点名称单独查看，点方块显示或隐藏",MUTED,app.small,0);
    int rows=(PART_COUNT+1)/2,row=(h-154)/rows;
    for(int i=0;i<PART_COUNT;i++){
        int x=side+10+(i/rows)*144,y=top+58+(i%rows)*row;
        BOOL on=(v.visible&PART_BIT(i))!=0;
        U32 tint=i<NECK_MUSCLE||i==CHEEK_FAT?GOLD:PART_BIT(i)&ORGAN_MASK?GREEN:0xf59079;
        if(app.hover==STUDY_CHOOSE+i||v.selected==i)rect(x+22,y,116,row-2,LAYER);
        rect(x+3,y+row/2-6,11,11,on?tint:LINE);
        if(!on)rect(x+5,y+row/2-4,7,7,PANEL);
        label(x+26,y,112,row-1,partNames[i],on?TEXT_MAIN:MUTED,app.regular,0);
        hit(x,y,22,row,STUDY_HIDE+i);
        hit(x+22,y,119,row,STUDY_CHOOSE+i);
    }
    int y=top+h-88;
    rect(side+12,y,276,1,LINE);
    wsprintfW(info,L"拆分   %d%%",(int)(v.explode*100+.5f));
    label(side+12,y+10,105,30,info,GREEN,app.bold,0);
    button(side+119,y+10,78,30,L"拆开 +",STUDY_OPEN,1);
    button(side+204,y+10,82,30,L"复原",STUDY_CLOSE,0);
    label(side+12,y+49,280,26,L"表演用参数模型  ·  不用于医疗判断",MUTED,app.small,0);
    y=app.h-70;
    button(12,y,88,32,app.playing?L"暂停":L"播放动作",PLAY,2);
    button(108,y,58,32,L"上一帧",PREV,0);
    button(174,y,58,32,L"下一帧",NEXT,0);
    int span=app.w-426,pos=span*app.frame/maxI(1,p->frames-1);
    rect(254,y+14,span,4,LINE);rect(254,y+14,pos,4,GREEN);rect(250+pos,y+7,8,18,GREEN);
    app.track=(RECT){254,y,254+span,y+32};hit(246,y,span+16,32,SEEK);
    wsprintfW(info,L"%04d / %04d",app.frame,p->frames-1);
    label(app.w-162,y,144,32,info,TEXT_MAIN,app.mono,1);
    label(14,y+38,app.w-28,22,faceOnly?
        L"拖动旋转   ·   滚轮缩放   ·   单击部件聚焦   ·   空格播放表情   ·   左右键逐帧":
        L"拖动旋转   ·   滚轮缩放   ·   单击部件聚焦   ·   空格播放   ·   左右键逐帧   ·   F 切换跟随表演与标准站姿",
        MUTED,app.small,0);
    app.renderNeeded=0;
}
void paint(void){
    canvas();app.hitCount=0;
    if(app.studying){studyPanel();return;}
    if(app.renderNeeded){
        BOOL refine=app.renderNeeded==2;
        int sizes[]={refine?1280:app.autoWidth,640,1280,1920},w=sizes[app.quality];
        U64 t=ticks();
        render(&app.viewport,&app.project,app.frame,activeCam(),w,w*9/16);
        app.refineAt=0;
        if(!app.quality&&!refine){
            U64 dt=ticks()-t;
            if(w<1280)app.refineAt=ticks()+300;
            if(dt>64)app.autoWidth=maxI(320,w-160);
            if(dt<23)app.autoWidth=minI(1280,w+160);
        }
    }
    int bottom=app.h-145;
    rect(0,0,app.w,app.h,BG);topBar();objects(bottom);properties(bottom);viewport(bottom);timeline(bottom);
    app.renderNeeded=0;
    if(app.mode){
        app.hitCount=0;
        int x=app.w/2-215,y=app.h/2-75;
        roundBox(x,y,430,150,PANEL);
        WCHAR text[100];wsprintfW(text,L"导出 1080p      %d / %d",app.done,app.project.frames);
        label(x+18,y+12,396,36,text,TEXT_MAIN,app.title,0);
        rect(x+18,y+55,394,6,LINE);rect(x+18,y+55,394*app.done/app.project.frames,6,GREEN);
        label(x+18,y+67,394,24,app.output,MUTED,app.small,0);
        button(x+150,y+104,130,30,L"停止并保留进度",STOP_JOB,1);
    }
}
