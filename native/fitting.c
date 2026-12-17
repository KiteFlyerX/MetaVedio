#include "ui.h"
#include "fit.h"

// This modal editor owns a one-actor preview, never a pointer to the active
// shot or credentials. Only the approved geometry and references are copied.
enum { WIDTH=1040,HEIGHT=630,SIDE=390,LEFT=16,RIGHT=420,TOP=91,LIST=826 };
enum {LOAD=1,SAVE_ORIGINAL,UNLINK,FLIP_VIEW,ESTIMATE,REVERT,ACCEPT,BACK,
    SHOW_PINS,TURN_LEFT,TURN_RIGHT,ALIGN,APPLY_POINTS,MATCH_VIEW,EXPRESSION,PLAY_FACE,TAB=40,POINT_ID=50};
typedef struct {Shape shape;U64 photo;FaceSet faces;U32 coat;} Record;
typedef struct {
    Project *model;
    int i,view,angle,selected,drag,ready,close,accept,hidden,dirty,hover;
    int history,emotion,playing;
    int directing,closed,clay;
    EyePreview eyes;
    U64 start;
    Record undo[24];
    Hit hit[48];int hits;
    WCHAR message[180],name[24];
    HDC dc;
    HBITMAP dib;
    HGDIOBJ before;
    HFONT normal,bold,title;
    U32 *bits;
    U32 image[SIDE*SIDE];
    Surface preview;
} Workspace;
static Workspace *ws;
static const WCHAR *const angleName[]={L"正面",L"斜侧面",L"正侧面"};
static const WCHAR *const expressions[]={L"自然",L"欣喜",L"疑惑",L"惊讶",L"难过",L"生气",L"释然"};
#define INK 0xeff4f6
#define DIM 0xaab6bf
#define GREEN 0x88e7c8
#define GOLD 0xffc984
static COLORREF rgb(U32 c){return RGB(c>>16,c>>8,c);}
static void box(int x,int y,int w,int h,U32 tint,int radius){
    SetDCBrushColor(ws->dc,rgb(tint));
    if(!radius){
        RECT r={x,y,x+w,y+h};
        FillRect(ws->dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    }else RoundRect(ws->dc,x,y,x+w+1,y+h+1,radius,radius);
}
static void textAt(int x,int y,int w,int h,const WCHAR *label,U32 tint,HFONT font,int center){
    RECT rect={x,y,x+w,y+h};
    SetTextColor(ws->dc,rgb(tint));SelectObject(ws->dc,font);
    DrawTextW(ws->dc,label,-1,&rect,DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX|(center?DT_CENTER:0));
}
static void action(int id,int x,int y,int w,int h,const WCHAR *label,int on){
    BOOL hot=ws->hover==id;
    U32 bg=on==2?GREEN:on?0x25453e:0x282f37;
    box(x,y,w,h,hot?mixColor(bg,0xffffff,30):bg,7);
    textAt(x,y,w,h,label,on==2?0x102725:on?GREEN:INK,ws->bold,1);
    if(ws->hits<COUNT(ws->hit))ws->hit[ws->hits++]=(Hit){{x,y,x+w,y+h},id};
}
static int findHit(int x,int y){
    for(int j=0;j<ws->hits;j++)
        if(PtInRect(&ws->hit[j].rect,(POINT){x,y}))return ws->hit[j].id;
    return 0;
}
static U64 photo(void){return referenceId(ws->model,ws->i,ws->view);}
static Guides *current(void){return &ws->model->faces[ws->i].guides[ws->view];}
static void notice(const WCHAR *text){lstrcpynW(ws->message,text,COUNT(ws->message));}
static void snapshot(void){
    if(ws->history==COUNT(ws->undo)){
        for(int j=1;j<ws->history;j++)ws->undo[j-1]=ws->undo[j];
        ws->history--;
    }
    const Project *p=ws->model;
    int i=ws->i;
    ws->undo[ws->history++]=(Record){p->profiles[i].shape,p->profiles[i].photo,p->faces[i],p->obj[i].color};
}
static void undo(void){
    if(!ws->history){notice(L"本次校准还没有可撤销的更改。");return;}
    Record *r=&ws->undo[--ws->history];
    Project *p=ws->model;int i=ws->i;
    p->profiles[i].shape=r->shape;p->profiles[i].photo=r->photo;
    p->faces[i]=r->faces;p->obj[i].color=r->coat;
    ws->dirty=TRUE;
    notice(L"已撤销上一次校准修改。");
}
static void refresh(void){
    Project *p=ws->model;
    int i=ws->i,cm=p->profiles[i].shape.height;
    Object *o=&p->obj[i];
    o->base.angle=(float)ws->angle;
    pictureCamera(&p->cam[0],cm?cm:(o->appearance?171:180),ws->angle,FALSE);
    // Never touch the director's timeline. This project is a private,
    // one-actor preview. Clean it before accepting or validating edits.
    int frame=ws->emotion?18:0;
    if(ws->playing){
        int tick=(int)(((ticks()-ws->start)*24/1000)%(48*(COUNT(expressions)-1)));
        ws->emotion=1+tick/48;
        frame=tick%48;
    }
    if(ws->emotion){
        p->drama.count=1;
        p->drama.beats[0]=(Beat){o->id,0,STAY,0,47,o->base,o->base};
        if(ws->playing)lstrcpyW(p->drama.beats[0].line,L"我们明天见。");
        lstrcpyW(p->reactions[0].mood,expressions[ws->emotion]);
    }
    ws->eyes.opening=ws->closed?0.f:-1.f;
    ws->eyes.clay=ws->clay;
    ws->eyes.aim=ws->directing;
    renderPortrait(&ws->preview,p,frame,SIDE,ws->directing||ws->closed||ws->clay?&ws->eyes:NULL);
    if(ws->emotion)clearBeats(p);
    for(int j=0;j<SIDE*SIDE;j++)if(!ws->preview.ids[j])ws->preview.pixels[j]=0x88888a;
    ws->dirty=FALSE;
}
static void tile(int x,const U32 *pixels){
    BITMAPINFO info={0};
    info.bmiHeader=(BITMAPINFOHEADER){40,SIDE,-SIDE,1,32,BI_RGB,0,0,0,0,0};
    StretchDIBits(ws->dc,x,TOP,SIDE,SIDE,0,0,SIDE,SIDE,pixels,&info,DIB_RGB_COLORS,SRCCOPY);
}
static int screenAt(int v){return (v*(SIDE-1)+127)/255;}
static int imageAt(int v){return limit((v*255+(SIDE-1)/2)/(SIDE-1),0,255);}
static void profileOverlay(const U32 *img,const Guides *g,BOOL mapped){
    ProfileTrace trace;
    if(!traceProfile(img,g,&trace)){
        textAt(LIST,224,196,24,L"轮廓不清晰 · 沿用参数",GOLD,ws->normal,0);
        return;
    }
    if(!ws->hidden){
        for(int k=0;k<=trace.rows;k++)
            box(LEFT+screenAt((int)trace.observed[k]),TOP+screenAt(g->point[0].y+k),2,2,GREEN,0);
    }
    if(!mapped||ws->angle!=90||ws->emotion){
        textAt(LIST,224,196,24,mapped?L"自然表情对齐 90° 可测量":L"请先校准正面照",DIM,ws->normal,0);
        return;
    }
    Mark projected[116];
    int diff=profileError(&ws->preview,&trace,projected);
    if(diff<0)return;
    if(!ws->hidden){
        for(int j=0;j*100<=96*trace.rows;j+=2)
            if((U32)projected[j].x<SIDE-2)
                box(RIGHT+projected[j].x,TOP+projected[j].y,2,2,GOLD,0);
    }
    WCHAR line[64];
    wsprintfW(line,L"平均横向偏差   %d.%d 像素",diff/10,diff%10);
    textAt(LIST,220,196,24,ws->hidden?L"侧脸轮廓已拟合":L"金色虚线 · 照片外缘",GOLD,ws->normal,0);
    textAt(LIST,244,196,24,line,INK,ws->normal,0);
}
static void setAngle(int view){
    ws->view=view;ws->angle=view*45;ws->selected=0;ws->dirty=TRUE;
    ws->closed=FALSE;
    Guides *g=current();
    if(photo()&&!g->enabled&&!g->point[0].x){
        // Old EHP4 portrait. Offer mark positions without changing geometry.
        estimateGuides(getPhoto(photo()),view,g);g->enabled=FALSE;
    }
    notice(view==FRONT_REF?L"按画面左右辨认位置。拖动照片上的标记，或选中右侧名称后点击照片定位。":
        view==SIDE_REF?L"正侧面需要看清鼻根、唇缘与下巴。鼻尖应朝右，朝左的照片请点「翻转」。":
        L"选用约 45° 的斜侧面，两眼均应可见。近眼在画面左侧，远眼在右侧。");
}
static void draw(void){
    if(ws->dirty)refresh();
    Project *p=ws->model;
    int index=ws->i;
    const Profile *a=&p->profiles[index];const Features *f=&p->faces[index].features;
    const Guides *g=current();
    const U32 *img=getPhoto(photo());
    WCHAR str[192];
    ws->hits=0;
    box(0,0,WIDTH,HEIGHT,0x11161c,0);
    box(0,0,WIDTH,54,0x1b2129,0);
    textAt(18,0,176,54,L"多角度面部校准",INK,ws->title,0);
    textAt(191,0,158,54,ws->name,DIM,ws->normal,0);
    for(int i=0;i<VIEW_TOTAL;i++){
        wsprintfW(str,L"%s  %d°  %s",angleName[i],45*i,referenceId(p,index,i)?L"●":L"○");
        action(TAB+i,348+i*126,10,118,34,str,i==ws->view);
    }
    wsprintfW(str,L"表情 · %s",expressions[ws->emotion]);
    action(EXPRESSION,746,10,139,34,str,ws->emotion!=0);
    action(PLAY_FACE,893,10,129,34,ws->playing?L"停止试演":L"播放试演",ws->playing?2:0);
    textAt(LEFT,55,175,35,L"定妆参考",INK,ws->bold,0);
    if(img)textAt(LEFT+215,55,175,35,g->enabled?L"已定位":L"待确认参考点",g->enabled?GREEN:GOLD,ws->normal,0);
    BOOL mapped=a->photo&&p->faces[index].guides[FRONT_REF].enabled;
    wsprintfW(str,L"%s    %d°",ws->clay?L"三维试镜 · 灰模":mapped?L"三维试镜 · 定妆纹理":L"三维试镜 · 基础材质",ws->angle);
    textAt(RIGHT,55,215,35,str,mapped?GREEN:INK,ws->bold,0);
    action(TURN_LEFT,RIGHT+218,60,42,25,L"−15°",0);
    action(ALIGN,RIGHT+266,60,76,25,L"对齐角度",0);
    action(TURN_RIGHT,RIGHT+348,60,42,25,L"+15°",0);
    tile(RIGHT,ws->preview.pixels);
    if(mapped){
        box(RIGHT+5,TOP+SIDE-25,325,21,0x1b2129,5);
        wsprintfW(str,L"拖动视线   ·   B %s   ·   L 换光   ·   D %s",ws->closed?L"睁眼":L"闭眼",ws->clay?L"定妆":L"灰模");
        textAt(RIGHT+8,TOP+SIDE-25,319,21,str,INK,ws->normal,1);
    }
    if(img){
        for(int y=0;y<SIDE;y++)for(int x=0;x<SIDE;x++){
            int u=(g->mirror?SIDE-1-x:x)*255*256/(SIDE-1),v=y*255*256/(SIDE-1);
            int j=u>>8,k=minI(j+1,255),lo=(v>>8)*256,hi=minI(lo+256,255*256);
            U32 upper=mixColor(img[lo+j],img[lo+k],u&255),lower=mixColor(img[hi+j],img[hi+k],u&255);
            ws->image[y*SIDE+x]=mixColor(upper,lower,v&255);
        }
        tile(LEFT,ws->image);
        if(ws->view==SIDE_REF)profileOverlay(img,g,mapped);
        if(!ws->hidden){
            for(int j=0;j<guideCount(ws->view);j++){
                int x=LEFT+screenAt(g->point[j].x),y=TOP+screenAt(g->point[j].y);
                int r=j==ws->selected?5:3;
                box(x-r-1,y-r-1,2*r+2,2*r+2,0x152027,12);
                box(x-r,y-r,2*r,2*r,j==ws->selected?GOLD:GREEN,12);
                box(x-1,y-1,2,2,0x152027,0);
            }
        }
    }else{
        box(LEFT,TOP,SIDE,SIDE,0x202730,6);
        textAt(LEFT,TOP+155,SIDE,38,L"载入这个角度的单人 PNG",INK,ws->title,1);
        textAt(LEFT,TOP+196,SIDE,26,L"均匀光照、头肩居中、纯色背景",DIM,ws->normal,1);
    }
    textAt(LIST,55,165,35,L"参考点    /    照片坐标",INK,ws->bold,0);
    if(img)for(int j=0;j<guideCount(ws->view);j++){
        int y=TOP+j*24;
        BOOL active=ws->selected==j;
        wsprintfW(str,L"%02d   %s",j+1,guideName(ws->view,j));
        box(LIST,y,196,23,active?0x423726:ws->hover==POINT_ID+j?0x334048:0x1c2229,3);
        textAt(LIST+8,y,107,23,str,active?GOLD:INK,ws->normal,0);
        wsprintfW(str,L"%3d , %3d",g->point[j].x,g->point[j].y);
        textAt(LIST+113,y,82,23,str,active?GOLD:DIM,ws->normal,0);
        ws->hit[ws->hits++]=(Hit){{LIST,y,LIST+196,y+23},POINT_ID+j};
    }
    if(ws->view!=FRONT_REF||!img){
        if(ws->view==OBLIQUE_REF&&img){
            if(ws->preview.fitYaw){
                wsprintfW(str,L"按参考角度查看   ≈ %d°",ws->preview.fitYaw);
                action(MATCH_VIEW,LIST,204,196,34,str,ws->angle==ws->preview.fitYaw);
                wsprintfW(str,L"斜侧面参与拟合  %d 层",ws->preview.fitRows[OBLIQUE_REF]);
                textAt(LIST,242,196,24,str,DIM,ws->normal,0);
            }else textAt(LIST,209,196,28,L"角度不确定 · 保留基础参数",DIM,ws->normal,0);
        }
        textAt(LIST,275,195,32,L"当前造型",GREEN,ws->bold,0);
        const int values[]={a->shape.face,a->shape.jaw,a->shape.eyes,a->shape.nose};
        const WCHAR *const captions[]={L"脸宽",L"下颌",L"眼距",L"鼻深"};
        for(int k=0;k<4;k++){
            wsprintfW(str,L"%s     %d %%",captions[k],values[k]?values[k]:100);
            textAt(LIST,311+k*29,195,29,str,INK,ws->normal,0);
        }
    }
    action(LOAD,LEFT,493,107,33,L"载入 PNG",0);
    action(SAVE_ORIGINAL,130,493,97,33,L"导出原图",0);
    action(FLIP_VIEW,234,493,73,33,L"翻转",0);
    action(UNLINK,314,493,92,33,L"移除参考",0);
    action(SHOW_PINS,RIGHT,493,106,33,ws->hidden?L"显示参考点":L"隐藏参考点",0);
    action(ESTIMATE,533,493,121,33,L"重新估算",0);
    action(APPLY_POINTS,661,493,149,33,L"按当前点校准",1);
    action(REVERT,LIST,493,196,33,L"撤销一步    Ctrl+Z",0);
    wsprintfW(str,L"眼裂高 %d    眉眼距 %d    鼻翼半宽 %d    唇宽 %d    唇厚 %d    下巴偏移 %d    颧骨偏移 %d    mm",
        f->lid?f->lid:9,f->brow?f->brow:16,f->wing?f->wing:17,(f->mouth?f->mouth:25)*2,
        f->lip?f->lip:12,f->chinOffset,f->cheekOffset);
    textAt(LEFT,535,777,27,str,DIM,ws->normal,0);
    if(a->locks&(LOCK_SHAPE|LOCK_COLORS))textAt(LIST,535,196,27,
        (a->locks&LOCK_SHAPE)?L"体型五官已锁定":L"颜色已锁定",GOLD,ws->bold,0);
    box(0,570,WIDTH,60,0x1b2129,0);
    textAt(LEFT,572,770,56,ws->message,INK,ws->normal,0);
    action(BACK,804,582,91,36,L"取消",0);action(ACCEPT,904,582,118,36,L"应用到角色",2);
}

static void update(void){
    Guides *g=current();
    ws->dirty=TRUE;
    g->enabled=guidesPlausible(g,ws->view);
    if(!g->enabled){notice(L"参考点位置不合理。请检查左右、上下顺序和间距，暂时保留上一次有效造型。");return;}
    if(applyGuides(ws->model,ws->i,ws->view)){
        notice(L"三维试镜已刷新。可用左右方向键转动，确认后点「应用到角色」。");ws->dirty=TRUE;
    }else notice(L"相关参数已锁定。可先保存标记，返回角色窗口解锁后再校准。");
}
static void command(HWND w,int id){
    if(id>=TAB&&id<TAB+VIEW_TOTAL){setAngle(id-TAB);return;}
    if(id>=POINT_ID&&id<POINT_ID+guideCount(ws->view)){
        ws->selected=id-POINT_ID;ws->hidden=FALSE;notice(L"点击照片中的对应位置，或直接拖动标记。");return;
    }
    Project *p=ws->model;int i=ws->i;
    WCHAR path[MAX_PATH]={0};
    switch(id){
        case BACK:ws->close=TRUE;return;
        case ACCEPT:
            if(!validProject(p)){notice(L"请先检查标记和人物设定。");return;}
            ws->accept=ws->close=TRUE;return;
        case REVERT:undo();return;
        case SHOW_PINS:ws->hidden=!ws->hidden;return;
        case ALIGN:ws->angle=ws->view*45;ws->closed=ws->playing=ws->emotion=0;ws->dirty=TRUE;return;
        case MATCH_VIEW:ws->angle=ws->preview.fitYaw;ws->closed=ws->playing=ws->emotion=0;ws->dirty=TRUE;return;
        case EXPRESSION:
            ws->playing=0;ws->emotion=(ws->emotion+1)%COUNT(expressions);ws->dirty=TRUE;
            notice(L"再次点击切换表情。表情试演只用于检查造型，不会写入剧情。");return;
        case PLAY_FACE:
            ws->playing=!ws->playing;ws->closed=ws->emotion=0;ws->start=ticks();ws->dirty=TRUE;
            notice(ws->playing?L"正在用同一句台词试演六种情绪。停止后回到自然表情。":L"试演结束，已恢复自然表情。");return;
        case TURN_LEFT:case TURN_RIGHT:
            ws->angle=(ws->angle+(id==TURN_LEFT?345:15))%360;ws->dirty=TRUE;return;
        case LOAD:{
            if(!pick(w,path,PNG_FILE,FALSE))return;
            U64 ref=readReference(path);
            if(!ref){notice(L"无法读入 PNG。需 8 位 RGB 或 RGBA 非交错图，单张最多 12 MiB，并检查照片缓存。");return;}
            snapshot();
            BOOL fitted=assignReference(p,i,ws->view,ref);
            ws->dirty=TRUE;ws->hidden=FALSE;
            notice(fitted?L"已初步校准。请核对参考点，必要时手动调整。":L"照片已保留，参数锁定或轮廓不清晰。可手动定位参考点。");
            return;
        }
    }
    if(!photo()){notice(L"请先载入这个角度的照片。");return;}
    Guides *g=current();
    switch(id){
        case SAVE_ORIGINAL:
            if(pick(w,path,PNG_FILE,TRUE))notice(exportReference(path,photo())?L"定妆原图已导出。":L"导出失败，请选择新的文件名。");return;
        case UNLINK:
            snapshot();memset(g,0,sizeof *g);
            if(ws->view==FRONT_REF)p->profiles[i].photo=0;
            else if(ws->view==OBLIQUE_REF)p->faces[i].oblique=0;
            else p->faces[i].side=0;
            ws->dirty=TRUE;
            notice(L"已移除当前参考，保留三维尺寸。移除正面照后恢复程序材质。");return;
        case ESTIMATE:case FLIP_VIEW:
            snapshot();
            if(id==FLIP_VIEW)g->mirror=!g->mirror;
            ws->hidden=FALSE;ws->dirty=TRUE;
            if(estimateGuides(getPhoto(photo()),ws->view,g))update();
            else notice(L"未找到可靠轮廓。当前显示示意点，请手动调整后校准。");
            return;
        case APPLY_POINTS:snapshot();update();return;
    }
}
static int nearest(int x,int y){
    int point=-1,dist=115;
    for(int j=0;j<guideCount(ws->view);j++){
        Mark m=current()->point[j];
        int a=x-LEFT-screenAt(m.x),b=y-TOP-screenAt(m.y);
        if(a*a+b*b<dist){dist=a*a+b*b;point=j;}
    }
    return point;
}
static void movePin(int x,int y){
    current()->point[ws->selected]=(Mark){imageAt(x-LEFT),imageAt(y-TOP)};
}
static void aimEyes(int x,int y){
    ws->eyes.x=clamp((RIGHT+SIDE*.5f-x)*.021f,-3.5f,3.5f);
    ws->eyes.z=clamp((TOP+SIDE*.37f-y)*.014f,-1.9f,1.9f);
    ws->dirty=TRUE;
}
static void releaseEyes(HWND w){
    ws->directing=FALSE;
    ws->eyes=(EyePreview){0};
    ws->dirty=TRUE;
    InvalidateRect(w,NULL,FALSE);
}
static LRESULT CALLBACK fitProc(HWND w,UINT event,WPARAM key,LPARAM lp){
    int x=(short)LOWORD(lp),y=(short)HIWORD(lp);
    switch(event){
        case WM_TIMER:
            if(ws->playing&&!ws->drag){ws->dirty=TRUE;InvalidateRect(w,NULL,FALSE);}
            return 0;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{
            PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);
            draw();BitBlt(dc,0,0,WIDTH,HEIGHT,ws->dc,0,0,SRCCOPY);EndPaint(w,&ps);
            return 0;
        }
        case WM_CLOSE:ws->close=TRUE;return 0;
        case WM_KEYDOWN:
            if(ws->drag||ws->directing)return 0;
            if(key=='D'&&!(lp&(1L<<30))&&ws->model->faces[ws->i].guides[0].enabled){
                ws->clay=!ws->clay;ws->dirty=TRUE;
                notice(ws->clay?L"已隐藏定妆颜色。转动模型或按 L 换光，观察鼻翼、脸颊和下颌。":L"已恢复定妆纹理。");
            }
            if(key=='B'&&!(lp&(1L<<30))&&ws->model->faces[ws->i].guides[0].enabled){
                ws->closed=!ws->closed;ws->dirty=TRUE;
            }
            if(key=='L'&&!(lp&(1L<<30))){
                float angle=ws->model->lightAngle;
                ws->model->lightAngle=angle==0?90.f:angle==90?180.f:0.f;
                ws->dirty=TRUE;
                notice(angle==0?L"试镜光线已旋转 90°。只影响当前预览。":
                    angle==90?L"试镜光线已旋转 180°。只影响当前预览。":L"已恢复默认试镜光线。");
            }
            if(key==VK_ESCAPE)command(w,BACK);
            if(key==VK_RETURN)command(w,ACCEPT);
            if(key=='Z'&&GetKeyState(VK_CONTROL)<0)command(w,REVERT);
            if(key>=VK_LEFT&&key<=VK_DOWN&&GetKeyState(VK_SHIFT)<0&&photo()){
                snapshot();
                Mark *m=&current()->point[ws->selected];
                m->x=limit(m->x+(key==VK_RIGHT)-(key==VK_LEFT),0,255);
                m->y=limit(m->y+(key==VK_DOWN)-(key==VK_UP),0,255);
                update();
            }else if(key==VK_LEFT||key==VK_RIGHT)command(w,key==VK_LEFT?TURN_LEFT:TURN_RIGHT);
            if(key>='1'&&key<='3')command(w,TAB+(int)key-'1');
            InvalidateRect(w,NULL,FALSE);return 0;
        case WM_LBUTTONDOWN:{
            int id=findHit(x,y);
            if(id)command(w,id);
            else if(x>=RIGHT&&x<RIGHT+SIDE&&y>=TOP&&y<TOP+SIDE&&ws->model->faces[ws->i].guides[0].enabled){
                SetCapture(w);ws->directing=TRUE;ws->closed=FALSE;
                aimEyes(x,y);notice(L"松开鼠标恢复视线。试镜中的视线与闭眼操作不会修改角色或剧情。");
            }
            else if(photo()&&!ws->hidden&&x>=LEFT&&x<LEFT+SIDE&&y>=TOP&&y<TOP+SIDE){
                int j=nearest(x,y);
                if(j>=0)ws->selected=j;
                snapshot();SetCapture(w);ws->drag=TRUE;
                movePin(x,y);notice(L"松开鼠标刷新造型。也可以按 Shift + 方向键微调当前点。");
            }
            InvalidateRect(w,NULL,FALSE);return 0;
        }
        case WM_MOUSEMOVE:{
            if(ws->directing){aimEyes(x,y);InvalidateRect(w,NULL,FALSE);return 0;}
            int hover=findHit(x,y);
            if(ws->drag)movePin(x,y);
            if(ws->drag||hover!=ws->hover)InvalidateRect(w,NULL,FALSE);
            ws->hover=hover;return 0;
        }
        case WM_LBUTTONUP:
            if(ws->directing){releaseEyes(w);ReleaseCapture();return 0;}
            if(ws->drag){
                movePin(x,y);ws->drag=FALSE;ReleaseCapture();update();InvalidateRect(w,NULL,FALSE);
            }
            return 0;
        case WM_CAPTURECHANGED:
            if(ws->directing)releaseEyes(w);
            if(ws->drag){ws->drag=FALSE;undo();InvalidateRect(w,NULL,FALSE);}
            return 0;
    }
    return DefWindowProcW(w,event,key,lp);
}
static HFONT makeFont(int height,int weight){
    return CreateFontW(-height,0,0,0,weight,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
}
static BOOL prepare(void){
    BITMAPINFO info={0};
    info.bmiHeader=(BITMAPINFOHEADER){40,WIDTH,-HEIGHT,1,32,BI_RGB,0,0,0,0,0};
    ws->dc=CreateCompatibleDC(NULL);
    if(!ws->dc)return FALSE;
    ws->dib=CreateDIBSection(ws->dc,&info,DIB_RGB_COLORS,(void **)&ws->bits,NULL,0);
    if(!ws->dib)return FALSE;
    ws->before=SelectObject(ws->dc,ws->dib);
    ws->normal=makeFont(14,400);ws->bold=makeFont(14,600);ws->title=makeFont(19,700);
    SelectObject(ws->dc,GetStockObject(NULL_PEN));SelectObject(ws->dc,GetStockObject(DC_BRUSH));
    SetBkMode(ws->dc,TRANSPARENT);
    int bytes=SIDE*SIDE*4;
    ws->preview.pixels=allocate(bytes);ws->preview.depth=allocate(bytes);ws->preview.ids=allocate(bytes);
    ws->preview.diffuse=allocate(bytes);ws->preview.bounce=allocate(bytes);
    return TRUE;
}
static void discard(void){
    if(ws->before)SelectObject(ws->dc,ws->before);
    if(ws->dib)DeleteObject(ws->dib);
    if(ws->dc)DeleteDC(ws->dc);
    if(ws->normal)DeleteObject(ws->normal);
    if(ws->bold)DeleteObject(ws->bold);
    if(ws->title)DeleteObject(ws->title);
    release(ws->preview.pixels);release(ws->preview.depth);release(ws->preview.ids);
    release(ws->preview.diffuse);release(ws->preview.bounce);
    release(ws->model);release(ws);ws=NULL;
}
static BOOL verifyWindow(HWND w){
    const WCHAR *const outputs[]={L"Fit-front.bmp",L"Fit-45.bmp",L"Fit-side.bmp"};
    for(int i=0;i<VIEW_TOTAL;i++){
        SendMessageW(w,WM_KEYDOWN,'1'+i,0);
        draw();GdiFlush();
        if(ws->view!=i||!bitmap(outputs[i],WIDTH,HEIGHT,ws->bits))return FALSE;
        if(i==OBLIQUE_REF&&ws->preview.fitYaw){
            command(w,MATCH_VIEW);draw();GdiFlush();
            if(!bitmap(L"Fit-match.bmp",WIDTH,HEIGHT,ws->bits))return FALSE;
        }
    }
    SendMessageW(w,WM_KEYDOWN,'1',0);draw();
    U32 original=digest(ws->preview.pixels,SIDE*SIDE*4);
    if(current()->enabled){
        SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(RIGHT+8,TOP+130));draw();
        if(!ws->directing||ws->eyes.x<=0)return FALSE;
        SendMessageW(w,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(RIGHT+370,TOP+130));draw();
        if(ws->eyes.x>=0)return FALSE;
        SendMessageW(w,WM_LBUTTONUP,0,0);draw();
        if(ws->directing||original!=digest(ws->preview.pixels,SIDE*SIDE*4))return FALSE;
        SendMessageW(w,WM_KEYDOWN,'B',0);draw();
        if(!ws->closed||original==digest(ws->preview.pixels,SIDE*SIDE*4))return FALSE;
        SendMessageW(w,WM_KEYDOWN,'B',0);draw();
        if(ws->closed||original!=digest(ws->preview.pixels,SIDE*SIDE*4))return FALSE;
        for(int i=0;i<3;i++){SendMessageW(w,WM_KEYDOWN,'L',0);draw();}
        if(ws->model->lightAngle||original!=digest(ws->preview.pixels,SIDE*SIDE*4))return FALSE;
        SendMessageW(w,WM_KEYDOWN,'D',0);draw();
        if(!ws->clay||original==digest(ws->preview.pixels,SIDE*SIDE*4))return FALSE;
        SendMessageW(w,WM_KEYDOWN,'D',0);draw();
        if(ws->clay||original!=digest(ws->preview.pixels,SIDE*SIDE*4))return FALSE;
    }
    command(w,EXPRESSION);draw();
    if(ws->model->drama.count||original==digest(ws->preview.pixels,SIDE*SIDE*4))return FALSE;
    command(w,PLAY_FACE);draw();command(w,PLAY_FACE);draw();
    if(ws->model->drama.count||original!=digest(ws->preview.pixels,SIDE*SIDE*4))return FALSE;
    if(!photo())return FALSE;
    Mark before=current()->point[0];
    int x=LEFT+screenAt(before.x),y=TOP+screenAt(before.y);
    SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
    SendMessageW(w,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x-5,y));
    SendMessageW(w,WM_LBUTTONUP,0,MAKELPARAM(x-5,y));
    if(current()->point[0].x>=before.x||ws->drag||!current()->enabled)return FALSE;
    command(w,REVERT);
    if(current()->point[0].x!=before.x)return FALSE;
    SendMessageW(w,WM_KEYDOWN,VK_RIGHT,0);
    if(ws->angle!=15)return FALSE;
    SendMessageW(w,WM_KEYDOWN,VK_RETURN,0);
    return ws->accept;
}
BOOL fitDialog(HWND owner,Project *p,int i,BOOL test){
    WNDCLASSW wc={0};
    wc.hInstance=GetModuleHandleW(NULL);wc.lpszClassName=L"EH.Fitting";
    wc.lpfnWndProc=fitProc;wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
    if(ws||(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS))return FALSE;
    ws=allocate(sizeof *ws);
    ws->model=allocate(sizeof(Project));setup(ws->model,0);
    Project *m=ws->model;
    int j=ws->i=insertObject(m,ACTOR,vec(0,0,0));
    m->obj[j].appearance=p->obj[i].appearance;m->obj[j].color=p->obj[i].color;
    m->profiles[j]=p->profiles[i];m->faces[j]=p->faces[i];
    lstrcpyW(ws->name,p->drama.roles[i].name);
    if(!prepare()){discard();return FALSE;}
    setAngle(FRONT_REF);
    RECT bounds;GetWindowRect(owner,&bounds);
    HWND w=CreateWindowExW(WS_EX_DLGMODALFRAME,wc.lpszClassName,L"定妆对照与面部校准",
        WS_CAPTION|WS_SYSMENU,maxI(0,(bounds.left+bounds.right-WIDTH-20)/2),maxI(0,(bounds.top+bounds.bottom-HEIGHT-46)/2),
        WIDTH+20,HEIGHT+46,owner,NULL,wc.hInstance,NULL);
    BOOL ok=w!=NULL;
    if(ok){
        if(test)ok=verifyWindow(w);
        else{
            EnableWindow(owner,FALSE);ShowWindow(w,SW_SHOW);SetFocus(w);SetTimer(w,1,40,NULL);
            MSG msg;
            while(!ws->close&&GetMessageW(&msg,NULL,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
            EnableWindow(owner,TRUE);SetActiveWindow(owner);
        }
        DestroyWindow(w);
    }
    ok=ok&&ws->accept;
    if(ok&&!test){
        p->profiles[i].photo=m->profiles[j].photo;
        p->profiles[i].shape=m->profiles[j].shape;
        p->faces[i]=m->faces[j];p->obj[i].color=m->obj[j].color;
    }
    discard();return ok;
}
